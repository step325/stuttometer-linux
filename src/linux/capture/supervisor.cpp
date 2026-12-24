#include "linux/capture/supervisor.hpp"

#include <iostream>

#include <unistd.h>

#include "linux/capture/event_filter.hpp"
#include "stuttometer/privilege_utils.hpp"

namespace stuttometer::linux_port {

namespace {

constexpr int STEP_INTERVAL_MS = 100;
constexpr uint64_t MS = 1'000'000;
constexpr uint64_t SEARCH_INTERVAL_NS = 250 * MS;    // until the game loads a graphics library
constexpr uint64_t RESCAN_INTERVAL_NS = 2000 * MS;   // libraries loaded later
constexpr uint64_t SILENCE_NOTICE_NS = 10'000 * MS;
constexpr auto DRIVER_QUERY_TIMEOUT = std::chrono::seconds(5);
constexpr uint32_t NO_PROCESS = STT_NO_PROCESS;

TargetBinder::AttachCall make_attach(BpfPrograms& programs) {
    return [&programs](int pid, int fd, const CallSite& site) -> std::shared_ptr<void> {
        CallProbe probe = programs.attach_call(pid, fd, site);
        return probe ? std::make_shared<CallProbe>(std::move(probe)) : nullptr;
    };
}

} // namespace

Supervisor::Supervisor(BpfPrograms& programs, const TriggerEngine& engine, const EventSink& sink,
                       const std::atomic<uint64_t>& present_count, const SupervisorOptions& options)
    : programs_(programs), engine_(engine), sink_(sink), present_count_(present_count), options_(options),
      binder_(getuid(), options.probe_pipelines, make_attach(programs)) {
    // An empty filter means "every process": close it before the caller attaches anything.
    apply_filter(NO_PROCESS);
}

void Supervisor::start() {
    stop_requested_.store(false, std::memory_order_release);
    thread_ = std::thread([this] { run(); });
}

void Supervisor::stop() noexcept {
    if (!thread_.joinable()) return;
    stop_requested_.store(true, std::memory_order_release);
    cancel_.signal();
    wake_.signal();
    thread_.join();
}

void Supervisor::set_target(uint32_t pid) noexcept {
    if (requested_pid_.exchange(pid, std::memory_order_acq_rel) != pid) wake_.signal();
}

void Supervisor::on_function_address(const FunctionAddress& item) noexcept {
    if (addresses_.push(item)) wake_.signal();
}

void Supervisor::run() noexcept {
    while (!stop_requested_.load(std::memory_order_acquire)) {
        try {
            step();
        } catch (const std::exception&) {
            // Out of memory or a /proc entry that vanished: the next step starts over.
        }
        wake_.wait(STEP_INTERVAL_MS);
    }
    binder_.unbind();
}

void Supervisor::step() {
    const uint64_t now_ns = get_current_qpc();
    follow_target(now_ns);
    if (options_.probe_frames) {
        place_probes(now_ns);
        report_silence(now_ns);
    }
    sample_counters(now_ns);
}

void Supervisor::apply_filter(uint32_t tgid) noexcept {
    stt_config config = make_filter(tgid);
    set_wanted_name(config, options_.target_name);
    programs_.write_config(config);
}

void Supervisor::follow_target(uint64_t now_ns) {
    const uint32_t pid = requested_pid_.load(std::memory_order_acquire);
    if (pid != 0) {
        if (follow_ != Follow::ONE || pid != bound_pid_) bind_target(pid, now_ns);
        return;
    }
    // While waiting for a named game nothing else is observed.
    const Follow wanted = engine_.is_target_waiting() ? Follow::NOTHING : Follow::EVERYTHING;
    if (follow_ == wanted) return;
    follow_ = wanted;
    bound_pid_ = 0;
    next_scan_ns_ = 0;
    if (wanted == Follow::EVERYTHING) {
        binder_.bind_all_processes();
        apply_filter(0);
    } else {
        apply_filter(NO_PROCESS);
        binder_.unbind();
    }
}

void Supervisor::bind_target(uint32_t pid, uint64_t now_ns) {
    follow_ = Follow::ONE;
    bound_pid_ = pid;
    bound_ns_ = now_ns;
    next_scan_ns_ = 0;
    silence_reported_ = false;
    ready_reported_ = false;
    presents_at_bind_ = present_count_.load(std::memory_order_relaxed);
    const BindResult result = binder_.bind(pid);
    apply_filter(result == BindResult::BOUND ? pid : NO_PROCESS);
    if (result == BindResult::FOREIGN_USER) {
        silence_reported_ = true;
        std::cerr << "error: [STUTTOMETER] The target, " << target_label()
                  << ", belongs to another user and is not observed. Start stuttometer as that user.\n";
    }
}

std::string Supervisor::target_label() const {
    return options_.redact ? "a redacted process" : "process " + std::to_string(bound_pid_);
}

void Supervisor::place_probes(uint64_t now_ns) {
    FunctionAddress item;
    while (addresses_.pop(item)) binder_.on_function_address(item.pid, item.api, item.address);
    if (now_ns >= next_scan_ns_) {
        binder_.scan();
        next_scan_ns_ = now_ns + (binder_.has_present_probe() ? RESCAN_INTERVAL_NS : SEARCH_INTERVAL_NS);
    }
    if (!drivers_queried_) query_drivers();
    if (follow_ != Follow::ONE || ready_reported_) return;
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

void Supervisor::query_drivers() {
    drivers_queried_ = true;
    DriverOffsets drivers = query_driver_offsets(driver_probe_path(), DRIVER_QUERY_TIMEOUT, cancel_.fd());
    if (stop_requested_.load(std::memory_order_acquire)) return;
    if (!drivers.error.empty()) {
        std::cerr << "warn: [STUTTOMETER] Vulkan driver functions not located (" << drivers.error
                  << "). Start stuttometer before the game, so that they can be learned from it.\n";
    }
    binder_.set_drivers(std::move(drivers));
    binder_.scan();
}

void Supervisor::sample_counters(uint64_t now_ns) {
    if (options_.sample_swap && follow_ == Follow::ONE && binder_.is_target_alive()) {
        if (const auto record = swap_.sample(bound_pid_, now_ns)) sink_.emit(*record, RingLane::USER);
    }
    if (options_.sample_thermal) {
        for (const EtwEventRecord& record : thermal_.sample(now_ns)) sink_.emit(record, RingLane::USER);
    }
}

void Supervisor::report_silence(uint64_t now_ns) {
    if (follow_ != Follow::ONE || silence_reported_ || now_ns < bound_ns_ + SILENCE_NOTICE_NS) return;
    if (!binder_.is_target_alive()) return;
    silence_reported_ = true;
    if (present_count_.load(std::memory_order_relaxed) != presents_at_bind_) return;
    std::cerr << "warn: [STUTTOMETER] No frames seen from " << target_label() << " in 10 s. ";
    if (!binder_.has_present_probe()) {
        std::cerr << "It has not loaded a graphics library: is it a launcher, or the wrong process?\n";
    } else {
        std::cerr << "Possible causes: it is paused or minimised; it is a 32-bit game that was already running "
                     "(start stuttometer first, then the game); it brings its own graphics driver "
                     "(Flatpak: same remedy).\n";
    }
}

} // namespace stuttometer::linux_port
