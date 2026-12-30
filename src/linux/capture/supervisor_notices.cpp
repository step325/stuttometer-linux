// What the supervisor tells the user about the target.
#include "linux/capture/supervisor.hpp"

#include <iostream>

#include "linux/notices.hpp"
#include "linux/platform_internal.hpp"

namespace stuttometer::linux_port {

namespace {

constexpr uint64_t SECOND = 1'000'000'000;
constexpr uint64_t SILENCE_NOTICE_NS = 10 * SECOND;
constexpr uint64_t LOG_SILENCE_NOTICE_NS = 30 * SECOND;  // MangoHud starts its log only once the game draws

} // namespace

std::string Supervisor::target_label() const {
    return options_.redact ? "a redacted process" : "process " + std::to_string(bound_pid_);
}

void Supervisor::refuse() {
    const GameInspection& refusal = binder_.refusal();
    const bool is_certain = refusal.verdict == AntiCheatVerdict::ANTI_CHEAT;
    std::cerr << "error: [STUTTOMETER] Refused: " << target_label() << " must not be probed. "
              << describe_inspection(refusal)
              << "\nIt has no probe now, and no option skips this check. To capture without touching the game, use\n"
                 "--frame-source mangohud: see \"Games with anti-cheat\" in the README.\n";
    refusal_exit_code_.store(is_certain ? EXIT_ANTI_CHEAT : EXIT_UNDETERMINED, std::memory_order_release);
}

// The process id may be given to another program: nothing with it is observed any more. A game known by its name
// is found again when it restarts, one known by its process id is not.
bool Supervisor::leave_ended_target() {
    if (follow_ != Follow::ONE) return false;
    if (has_target_ended_) return true;
    if (binder_.is_target_alive()) return false;
    has_target_ended_ = true;
    apply_filter(STT_NO_PROCESS);
    binder_.unbind();
    if (options_.target_name.empty()) {
        std::cerr << "warn: [STUTTOMETER] The target has ended: " << target_label()
                  << ". It was chosen by its process id, which it will not have again: stop this capture, and start a new one "
                     "when the game runs.\n";
    }
    return true;
}

// Frames of the previous target may still arrive for a moment after a change.
bool Supervisor::has_seen_frames() const noexcept {
    return frames_.present_count().load(std::memory_order_acquire) != presents_at_bind_ &&
           frames_.last_present_pid().load(std::memory_order_relaxed) == bound_pid_;
}

void Supervisor::report_ready() {
    if (follow_ != Follow::ONE || ready_reported_) return;
    if (options_.log != nullptr) {
        const LogState state = options_.log->settled_state();
        ready_reported_ = state == LogState::READING || state == LogState::NOT_PER_FRAME;
        if (state == LogState::READING) {
            std::cerr << "info: [STUTTOMETER] Watching the frames of " << target_label() << " (MangoHud log, no probe).\n";
        } else if (state == LogState::NOT_PER_FRAME) {
            silence_reported_ = true;
            std::cerr << "error: [STUTTOMETER] The MangoHud log of " << target_label()
                      << " does not have one line for each frame, so it cannot be used. Remove log_interval from the "
                         "MangoHud settings, or set it to 0, and restart the game.\n";
        }
        return;
    }
    if (!uses_probes()) {
        // The first frame proves that this driver can be observed: before it there is nothing to announce.
        if (!has_seen_frames()) return;
        ready_reported_ = true;
        std::cerr << "info: [STUTTOMETER] Watching the frames of " << target_label() << " (from the kernel, no probe).\n";
        return;
    }
    if (binder_.has_stale_library()) {
        // Offsets of the new file mean nothing in the old code, so that file gets no probe.
        ready_reported_ = silence_reported_ = true;
        std::cerr << "error: [STUTTOMETER] A graphics library of " << target_label()
                  << " was replaced on disk while it was running (driver update). It is not probed and frames may be "
                     "missing: restart the game.\n";
    } else if (binder_.has_present_probe()) {
        ready_reported_ = true;
        std::cerr << "info: [STUTTOMETER] Watching the frames of " << target_label() << " ("
                  << binder_.probe_count() << " probes).\n";
    }
}

void Supervisor::report_silence(uint64_t now_ns) {
    const uint64_t limit_ns = options_.log != nullptr ? LOG_SILENCE_NOTICE_NS : SILENCE_NOTICE_NS;
    if (follow_ != Follow::ONE || silence_reported_ || doubt_ns_ != 0 || now_ns < bound_ns_ + limit_ns) return;
    if (!binder_.is_target_alive()) return;
    silence_reported_ = true;
    if (has_seen_frames()) return;
    std::cerr << "warn: [STUTTOMETER] No frames seen from " << target_label() << " in " << limit_ns / SECOND << " s. ";
    if (options_.log != nullptr) {
        std::cerr << (options_.log->state() == LogState::NO_LOG
                          ? "It writes no MangoHud log. Start the game with this in its launch options, with a folder that exists:\n"
                            "MANGOHUD_CONFIG=autostart_log=1,output_folder=/path/to/folder mangohud %command%\n"
                          : "Its MangoHud log has no new lines: is the game paused?\n");
    } else if (!uses_probes()) {
        std::cerr << "Frames can be seen from the kernel only with the NVIDIA driver and a desktop with explicit sync, in games "
                     "that use Vulkan or GLX. If this is the game and not its launcher, and it is not paused or minimised, choose another --frame-source.\n";
    } else {
        explain_missing_probe_frames();
    }
}

void Supervisor::explain_missing_probe_frames() const {
    const std::string& failure = programs_.last_error(Subsystem::FRAMES);
    if (!binder_.has_present_probe() && !failure.empty()) {
        std::cerr << "A probe could not be placed: " << failure << ".\n";
    } else if (!binder_.has_present_probe()) {
        std::cerr << "It has not loaded a graphics library: is it a launcher, or the wrong process?\n";
    } else {
        if (linux_impl::may_miss_threads(linux_impl::kernel_release())) {
            std::cerr << "This kernel may show only those of the main thread: Linux 6.6.35, 6.9.5 or newer is needed. ";
        }
        std::cerr << "Possible causes: it is paused or minimised; it is a 32-bit game that was already running "
                     "(start stuttometer first, then the game); it brings its own graphics driver "
                     "(Flatpak: same remedy).\n";
    }
}

} // namespace stuttometer::linux_port
