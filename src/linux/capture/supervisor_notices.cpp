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

void Supervisor::report_ready() {
    if (follow_ != Follow::ONE || ready_reported_) return;
    if (options_.log != nullptr) {
        const LogState state = options_.log->state();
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
    if (present_count_.load(std::memory_order_relaxed) != presents_at_bind_) return;
    std::cerr << "warn: [STUTTOMETER] No frames seen from " << target_label() << " in " << limit_ns / SECOND << " s. ";
    if (options_.log != nullptr) {
        std::cerr << (options_.log->state() == LogState::NO_LOG
                          ? "It writes no MangoHud log. Start the game with this in its launch options, with a folder that exists:\n"
                            "MANGOHUD_CONFIG=autostart_log=1,output_folder=/path/to/folder mangohud %command%\n"
                          : "Its MangoHud log has no new lines: is the game paused?\n");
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
