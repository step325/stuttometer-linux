#pragma once

// Slow-path thread of a capture: follows the target, places probes, samples counters and
// tells the user when no frames arrive.

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

#include "linux/capture/address_queue.hpp"
#include "linux/capture/bpf_programs.hpp"
#include "linux/capture/event_sink.hpp"
#include "linux/capture/present_translator.hpp"
#include "linux/capture/sampler.hpp"
#include "linux/capture/target_binder.hpp"
#include "linux/capture/wake_event.hpp"
#include "linux/mangohud/log_finder.hpp"
#include "linux/mangohud/log_reader.hpp"
#include "stuttometer/linux/frame_source.hpp"
#include "stuttometer/trigger_engine.hpp"

namespace stuttometer::linux_port {

struct SupervisorOptions {
    MangoHudLogReader* log{nullptr};  // set exactly when the source is the log
    bool probe_pipelines{true};
    bool sample_swap{true};
    bool sample_thermal{true};
    std::string target_name{};  // reported by the kernel as soon as it starts
    bool redact{false};         // no process ids in messages
    FrameSource source{FrameSource::PROBE};  // only PROBE ever places one
};

class Supervisor {
public:
    Supervisor(BpfPrograms& programs, const TriggerEngine& engine, const EventSink& sink,
               const PresentTranslator& frames, const SupervisorOptions& options);
    ~Supervisor() { stop(); }
    Supervisor(const Supervisor&) = delete;
    Supervisor& operator=(const Supervisor&) = delete;

    void start();
    void stop() noexcept;

    // 0 means no fixed target. Safe on any thread; wakes the supervisor only on a change.
    void set_target(uint32_t pid) noexcept;
    // Not 0 once a game was refused: the capture has to end with this exit code.
    int refusal_exit_code() const noexcept { return refusal_exit_code_.load(std::memory_order_acquire); }
    // Called by the frames consumer.
    void on_function_address(const FunctionAddress& item) noexcept;

private:
    enum class Follow : uint8_t { UNSET, NOTHING, ONE };

    void run() noexcept;
    void step();
    bool uses_probes() const noexcept { return options_.source == FrameSource::PROBE; }
    std::string target_label() const;
    void follow_target(uint64_t now_ns);
    void bind_target(uint32_t pid, uint64_t now_ns);
    bool leave_ended_target();
    bool has_seen_frames() const noexcept;
    void place_probes(uint64_t now_ns);
    void query_drivers();
    bool check_guard(uint64_t now_ns);
    void refuse();
    void follow_log(uint64_t now_ns);
    void report_ready();
    void sample_counters(uint64_t now_ns);
    void report_silence(uint64_t now_ns);
    void explain_missing_probe_frames() const;
    void apply_filter(uint32_t tgid) noexcept;

    BpfPrograms& programs_;
    const TriggerEngine& engine_;
    const EventSink sink_;
    const PresentTranslator& frames_;
    const SupervisorOptions options_;

    WakeEvent wake_;
    WakeEvent cancel_;
    std::atomic<bool> stop_requested_{false};
    std::atomic<uint32_t> requested_pid_{0};
    std::atomic<int> refusal_exit_code_{0};
    AddressQueue addresses_;

    // Supervisor thread only.
    TargetBinder binder_;
    SwapSampler swap_;
    ThermalSampler thermal_;
    Follow follow_{Follow::UNSET};
    uint32_t bound_pid_{0};
    uint64_t bound_ns_{0};
    uint64_t presents_at_bind_{0};
    uint64_t next_scan_ns_{0};
    uint64_t next_check_ns_{0};
    uint64_t doubt_ns_{0};  // since when the target could not be checked; 0: no doubt
    LogId log_id_{};
    bool drivers_queried_{false};
    bool silence_reported_{false};
    bool ready_reported_{false};
    bool has_target_ended_{false};
    uint32_t filter_generation_{0};

    std::thread thread_;
};

} // namespace stuttometer::linux_port
