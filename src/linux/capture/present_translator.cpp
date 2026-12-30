#include "linux/capture/present_translator.hpp"

namespace stuttometer::linux_port {

namespace {

constexpr uint16_t PRESENT_STOP_ID = 43;
constexpr uint8_t OPCODE_STOP = 2;
constexpr uint16_t GRAPHICS_PIPELINE_ID = 64;
constexpr uint16_t COMPUTE_PIPELINE_ID = 158;
constexpr uint16_t AUDIO_DEVICE_STARVED_ID = 48;
constexpr uint32_t UNKNOWN_PRESENT_FIELD = 0xFFFFFFFFU;
constexpr uint64_t API_SILENCE_NS = PAUSE_CEILING_US * 1000U;

bool is_failed_present(const stt_event& event) noexcept {
    const auto result = static_cast<int64_t>(event.b);
    if (event.c == STT_API_VK_PRESENT) return result < 0;  // VK_SUBOPTIMAL_KHR is positive: presented
    return event.c == STT_API_EGL_SWAP && (event.b & 0xFFFFFFFFU) == 0;
}

} // namespace

void PresentTranslator::on_event(const stt_event& event) noexcept {
    switch (event.kind) {
        case STT_KIND_PRESENT: return on_present(event);
        case STT_KIND_PIPELINE: return on_pipeline(event);
        case STT_KIND_AUDIO_XRUN: return on_audio_underrun(event);
        case STT_KIND_PROC_EXEC:
        case STT_KIND_PROC_RENAME: return on_process_start(event);
        case STT_KIND_PROC_EXIT: return on_process_exit(event);
        default: return;
    }
}

// With Zink or a similar layer one frame crosses two APIs, possibly on two threads. Only one
// may drive the pacing statistics: Vulkan wins, otherwise the first one seen.
bool PresentTranslator::is_elected_api(const stt_event& event) noexcept {
    const uint64_t key = make_thread_key(event.pid, 0);
    ApiEntry entry{};
    const bool known = process_apis_.lookup(key, entry);
    const bool silent = !known || event.ts_ns > entry.last_ns + API_SILENCE_NS;
    if (!silent && entry.api != event.c && event.c != STT_API_VK_PRESENT) return false;
    process_apis_.insert(key, {event.ts_ns, event.c, 0});
    return true;
}

void PresentTranslator::on_present(const stt_event& event) noexcept {
    EtwEventRecord record = make_record(event, EventCategory::DXGI, OPCODE_STOP, PRESENT_STOP_ID);
    record.payload.dxgi_present = {UNKNOWN_PRESENT_FIELD, UNKNOWN_PRESENT_FIELD};
    if (is_failed_present(event) || !is_elected_api(event)) {
        sink_.emit_ndjson_only(record);
        return;
    }

    const uint64_t swapchain_key = make_swapchain_key(event.pid, event.a);
    LastPresentEntry previous{};
    const bool has_previous = last_presents_.lookup(swapchain_key, previous);
    const PresentDeltaResult delta = calculate_effective_present_duration(
        event.ts_ns, previous.last_present_qpc, event.ts_ns - event.dur_ns, get_qpc_frequency(), PAUSE_CEILING_US,
        engine_.vblank_interval_ms(), PRESENT_STOP_ID, previous.last_stop_event_id);
    if (!has_previous || event.ts_ns >= previous.last_present_qpc) {
        last_presents_.insert(swapchain_key, {event.ts_ns, event.pid, event.tid, PRESENT_STOP_ID});
    }

    record.duration_us = capped_us(delta.effective_dur_us * 1000U, PAUSE_CEILING_US);
    sink_.emit(record, RingLane::USER);
    last_present_pid_.store(event.pid, std::memory_order_relaxed);
    present_count_.fetch_add(1, std::memory_order_release);
    feed_engine(event, delta, swapchain_key);
}

void PresentTranslator::feed_engine(const stt_event& event, const PresentDeltaResult& delta,
                                    uint64_t swapchain_key) noexcept {
    // Without a target the compositor is ignored: it stops presenting when the desktop is idle.
    const uint32_t compositor = compositor_pid_.load(std::memory_order_relaxed);
    const bool is_idle_compositor = engine_.active_target_pid() == 0 && compositor != 0 && event.pid == compositor;
    if (delta.is_baseline_reset || delta.effective_dur_us == 0 || is_idle_compositor) return;
    engine_.on_dxgi_present(event.pid, event.tid, static_cast<double>(delta.effective_dur_us) / 1000.0, event.ts_ns,
                            swapchain_key, static_cast<uint8_t>(std::min<uint32_t>(event.cpu, 255U)));
}

void PresentTranslator::on_pipeline(const stt_event& event) noexcept {
    const bool is_compute = event.c == STT_API_VK_COMPUTE_PIPELINE;
    EtwEventRecord record = make_record(event, EventCategory::D3D12_PSO_CREATE, OPCODE_STOP,
                                        is_compute ? COMPUTE_PIPELINE_ID : GRAPHICS_PIPELINE_ID);
    record.flags = is_compute ? EventFlags::D3D12_COMPUTE_PSO : EventFlags::D3D12_GRAPHICS_PSO;
    sink_.emit(record, RingLane::USER);
}

void PresentTranslator::on_audio_underrun(const stt_event& event) noexcept {
    EtwEventRecord record = make_record(event, EventCategory::AUDIO, 0, AUDIO_DEVICE_STARVED_ID);
    record.auxiliary_data = AUDIO_DEVICE_STARVED_ID;
    record.flags = EventFlags::AUDIO_BUFFER_UNDERRUN;
    record.payload.audio.glitch_count = 1;
    sink_.emit(record, RingLane::USER);
    engine_.on_audio_glitch(event.pid, event.tid, 1, event.ts_ns, record.cpu_index);
}

void PresentTranslator::on_process_start(const stt_event& event) noexcept {
    sink_.emit_ndjson_only(make_record(event, EventCategory::PROCESS, 1, 1));
    engine_.on_process_launched(event.pid, event_name(event));
}

void PresentTranslator::on_process_exit(const stt_event& event) noexcept {
    sink_.emit_ndjson_only(make_record(event, EventCategory::PROCESS, 2, 2));
    engine_.on_process_terminated(event.pid);
}

} // namespace stuttometer::linux_port
