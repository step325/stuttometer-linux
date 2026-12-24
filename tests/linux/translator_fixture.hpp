#pragma once

// A real flight recorder and trigger engine behind the translators under test.

#include "test_common.hpp"
#include "linux/capture/present_translator.hpp"
#include "linux/capture/system_translator.hpp"

#include <vector>

namespace stt_test {

using namespace stuttometer;
using namespace stuttometer::linux_port;

inline constexpr uint64_t MS = 1'000'000;
inline constexpr uint32_t GAME = 4242;
inline constexpr uint32_t RENDER_TID = 4250;

inline TriggerConfig make_trigger_config(uint32_t target_pid) {
    TriggerConfig config;
    config.target_pid = target_pid;
    config.vblank_interval_ms = 16.67;
    config.present_threshold_ms = 16.67;
    return config;
}

struct Fixture {
    explicit Fixture(uint32_t target_pid = GAME)
        : recorder(65536, 1'000'000'000ULL), engine(make_trigger_config(target_pid), 1'000'000'000ULL) {}

    FlightRecorder recorder;
    TriggerEngine engine;
    std::atomic<NdjsonWriter*> writer{nullptr};
    std::atomic<uint32_t> compositor{0};
    EventSink sink{recorder, writer};
    PresentTranslator frames{sink, engine, compositor};
    SystemTranslator system{sink};

    std::vector<EtwEventRecord> records(EventCategory category) const {
        std::vector<EtwEventRecord> found;
        for (const auto& record : recorder.snapshot(0, UINT64_MAX)) {
            if (record.category == static_cast<uint16_t>(category)) found.push_back(record);
        }
        return found;
    }
};

inline stt_event make_event(stt_kind kind, uint64_t ts_ns, uint64_t dur_ns) {
    stt_event event{};
    event.kind = static_cast<__u16>(kind);
    event.ts_ns = ts_ns;
    event.dur_ns = dur_ns;
    event.pid = GAME;
    event.tid = RENDER_TID;
    event.cpu = 3;
    return event;
}

inline stt_event make_present(uint64_t ts_ns, stt_api api = STT_API_VK_PRESENT, int64_t result = 0,
                              uint64_t swapchain = 0x10) {
    stt_event event = make_event(STT_KIND_PRESENT, ts_ns, 1 * MS);
    event.a = swapchain;
    event.b = static_cast<uint64_t>(result);
    event.c = api;
    return event;
}

} // namespace stt_test
