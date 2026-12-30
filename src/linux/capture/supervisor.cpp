#include "linux/capture/supervisor.hpp"

#include <iostream>
#include <utility>

#include <unistd.h>

#include "linux/capture/event_filter.hpp"
#include "stuttometer/privilege_utils.hpp"

namespace stuttometer::linux_port {

namespace {

constexpr int STEP_INTERVAL_MS = 100;
constexpr uint64_t MS = 1'000'000;
constexpr uint64_t SEARCH_INTERVAL_NS = 250 * MS;    // until the game loads a graphics library
constexpr uint64_t RESCAN_INTERVAL_NS = 2000 * MS;   // libraries loaded later
constexpr uint64_t CHECK_INTERVAL_NS = 250 * MS;     // an anti-cheat may be loaded at any time
constexpr uint64_t DOUBT_LIMIT_NS = 5000 * MS;       // a game that starts or ends cannot be read for a moment
constexpr auto DRIVER_QUERY_TIMEOUT = std::chrono::seconds(5);
constexpr uint32_t NO_PROCESS = STT_NO_PROCESS;

TargetBinder::AttachCall make_attach(BpfPrograms& programs) {
    return [&programs](int pid, int fd, const CallSite& site) -> std::shared_ptr<void> {
        CallProbe probe = programs.attach_call(pid, fd, site);
        return probe ? std::make_shared<CallProbe>(std::move(probe)) : nullptr;
    };
}

ProbeGuard make_guard(const std::atomic<bool>& cancel) {
    const InspectionLimits limits{.cancel = &cancel};
    return {[limits](uint32_t pid) { return inspect_game_process(pid, limits); }, inspect_loaded_modules, identify_program};
}

} // namespace

Supervisor::Supervisor(BpfPrograms& programs, const TriggerEngine& engine, const EventSink& sink,
                       const PresentTranslator& frames, const SupervisorOptions& options)
    : programs_(programs), engine_(engine), sink_(sink), frames_(frames), options_(options),
      binder_(getuid(), options.probe_pipelines, options.source == FrameSource::PROBE ? make_attach(programs) : TargetBinder::AttachCall{},
              options.source == FrameSource::PROBE ? make_guard(stop_requested_) : ProbeGuard{}) {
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
    if (refusal_exit_code() != 0) return;  // the main loop is about to end the capture
    if (leave_ended_target()) return;
    if (uses_probes()) {
        place_probes(now_ns);
    } else if (options_.log != nullptr) {
        follow_log(now_ns);
    } else {
        report_ready();
    }
    report_silence(now_ns);
    sample_counters(now_ns);
}

void Supervisor::apply_filter(uint32_t tgid) noexcept {
    stt_config config = make_filter(tgid);
    set_wanted_name(config, options_.target_name);
    config.generation = ++filter_generation_;
    programs_.write_config(config);
}

void Supervisor::follow_target(uint64_t now_ns) {
    const uint32_t pid = requested_pid_.load(std::memory_order_acquire);
    if (pid != 0) {
        if (follow_ != Follow::ONE || pid != bound_pid_) bind_target(pid, now_ns);
        return;
    }
    // While waiting for a named game nothing else is observed.
    if (follow_ == Follow::NOTHING) return;
    follow_ = Follow::NOTHING;
    bound_pid_ = 0;
    next_scan_ns_ = doubt_ns_ = 0;
    apply_filter(NO_PROCESS);
    binder_.unbind();
    if (options_.log != nullptr) options_.log->follow(0, UniqueFd());
}

void Supervisor::bind_target(uint32_t pid, uint64_t now_ns) {
    follow_ = Follow::ONE;
    bound_pid_ = pid;
    bound_ns_ = now_ns;
    next_scan_ns_ = next_check_ns_ = doubt_ns_ = 0;
    silence_reported_ = false;
    ready_reported_ = false;
    has_target_ended_ = false;
    log_id_ = {};
    if (options_.log != nullptr) options_.log->follow(0, UniqueFd());
    presents_at_bind_ = frames_.present_count().load(std::memory_order_acquire);
    const BindResult result = binder_.bind(pid);
    apply_filter(result == BindResult::BOUND ? pid : NO_PROCESS);
    if (result == BindResult::FOREIGN_USER) {
        silence_reported_ = true;
        std::cerr << "error: [STUTTOMETER] The target, " << target_label()
                  << ", belongs to another user and is not observed. Start stuttometer as that user.\n";
        has_target_ended_ = true;  // nothing to follow, and already said
    } else if (result == BindResult::GONE && options_.target_name.empty()) {
        std::cerr << "error: [STUTTOMETER] There is no " << target_label()
                  << " to observe. Stop this capture and start it with the process id of the game, or with its name.\n";
        has_target_ended_ = true;
    }
}

// Returns whether the target may have probes. A refusal is final only when an anti-cheat was found, or when
// the target still cannot be checked after a while; until then it has no probe either.
bool Supervisor::check_guard(uint64_t now_ns) {
    if (follow_ != Follow::ONE) return true;
    if (doubt_ns_ != 0 && now_ns >= next_check_ns_ && binder_.is_target_alive()) {
        if (binder_.bind(bound_pid_) == BindResult::BOUND) {
            doubt_ns_ = next_scan_ns_ = 0;
            apply_filter(bound_pid_);
        }
        next_check_ns_ = now_ns + CHECK_INTERVAL_NS;
    } else if (doubt_ns_ == 0 && now_ns >= next_check_ns_) {
        binder_.recheck();
        next_check_ns_ = now_ns + CHECK_INTERVAL_NS;
    }
    if (binder_.refusal().allows_probes()) return true;
    if (doubt_ns_ == 0) {
        doubt_ns_ = now_ns;
        apply_filter(NO_PROCESS);
    }
    const bool is_certain = binder_.refusal().verdict == AntiCheatVerdict::ANTI_CHEAT;
    if (is_certain || (now_ns >= doubt_ns_ + DOUBT_LIMIT_NS && binder_.is_target_alive())) refuse();
    return false;
}

void Supervisor::place_probes(uint64_t now_ns) {
    // First, while there is no probe: this can take seconds, and the guard does not run meanwhile.
    if (!drivers_queried_) query_drivers();
    if (!check_guard(now_ns)) return;
    FunctionAddress item;
    while (addresses_.pop(item)) binder_.on_function_address(item.pid, item.api, item.address);
    if (now_ns >= next_scan_ns_) {
        binder_.scan();
        next_scan_ns_ = now_ns + (binder_.has_present_probe() ? RESCAN_INTERVAL_NS : SEARCH_INTERVAL_NS);
    }
    if (check_guard(now_ns)) report_ready();  // the searches above check as well
}

// The log is found through the open files of the target: nothing in it is touched.
void Supervisor::follow_log(uint64_t now_ns) {
    if (follow_ != Follow::ONE) return;
    if (now_ns >= next_scan_ns_ && binder_.is_target_alive()) {
        LogSearch search = find_mangohud_log(bound_pid_, log_id_);
        const bool has_log = search.file || search.is_current_open;
        if (search.file) {
            log_id_ = search.id;
            options_.log->follow(bound_pid_, std::move(search.file));
        }
        next_scan_ns_ = now_ns + (has_log ? RESCAN_INTERVAL_NS : SEARCH_INTERVAL_NS);
    }
    report_ready();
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
}

void Supervisor::sample_counters(uint64_t now_ns) {
    if (options_.sample_swap && follow_ == Follow::ONE && binder_.is_target_alive()) {
        if (const auto record = swap_.sample(bound_pid_, now_ns)) sink_.emit(*record, RingLane::USER);
    }
    if (options_.sample_thermal) {
        for (const EtwEventRecord& record : thermal_.sample(now_ns)) sink_.emit(record, RingLane::USER);
    }
}

} // namespace stuttometer::linux_port
