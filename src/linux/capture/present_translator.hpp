#pragma once

// Turns frames-ring events (presents, pipeline creation, underruns, process lifecycle)
// into records and trigger engine calls. Runs on the frames consumer thread only.

#include <atomic>
#include <cstdint>

#include "linux/capture/event_sink.hpp"
#include "stuttometer/etw_session.hpp"
#include "stuttometer/internal/set_associative_cache.hpp"
#include "stuttometer/trigger_engine.hpp"

namespace stuttometer::linux_port {

class PresentTranslator {
public:
    PresentTranslator(const EventSink& sink, TriggerEngine& engine, const std::atomic<uint32_t>& compositor_pid)
        : sink_(sink), engine_(engine), compositor_pid_(compositor_pid) {}

    void on_event(const stt_event& event) noexcept;

    // Successful presents seen so far; read by the supervisor for the "no frames" notice.
    const std::atomic<uint64_t>& present_count() const noexcept { return present_count_; }
    const std::atomic<uint32_t>& last_present_pid() const noexcept { return last_present_pid_; }

private:
    struct ApiEntry {
        uint64_t last_ns{0};
        uint32_t api{0};
        uint32_t pad{0};
    };

    void on_present(const stt_event& event) noexcept;
    void on_pipeline(const stt_event& event) noexcept;
    void on_audio_underrun(const stt_event& event) noexcept;
    void on_process_start(const stt_event& event) noexcept;
    void on_process_exit(const stt_event& event) noexcept;
    bool is_elected_api(const stt_event& event) noexcept;
    void feed_engine(const stt_event& event, const PresentDeltaResult& delta, uint64_t swapchain_key) noexcept;

    EventSink sink_;
    TriggerEngine& engine_;
    const std::atomic<uint32_t>& compositor_pid_;
    std::atomic<uint64_t> present_count_{0};
    std::atomic<uint32_t> last_present_pid_{0};
    internal::SetAssociativeCache<LastPresentEntry, 2048, 8> last_presents_;
    internal::SetAssociativeCache<ApiEntry, 512, 8> process_apis_;
};

} // namespace stuttometer::linux_port
