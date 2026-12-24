// Ring events to engine records (present_translator.cpp, system_translator.cpp).
//
// Input: one setup byte, then records of one control byte and one raw stt_event. The size
// check of the ring consumer is private, so an incomplete last record is dropped here as well.
#include "fuzz_common.hpp"
#include "linux/capture/present_translator.hpp"
#include "linux/capture/routine_names.hpp"
#include "linux/capture/system_translator.hpp"

#include <memory>

using namespace stuttometer;
using namespace stuttometer::linux_port;

namespace {

constexpr size_t MAX_EVENTS = 128;
constexpr size_t RECORDER_SLOTS = 1024;
constexpr uint32_t COMPOSITOR = 3;

enum Control : uint8_t {
    RELATIVE_TIME = 1,  // shortly after the previous event, as in a real stream
    KNOWN_KIND = 2,
    FEW_THREADS = 4,    // lets events of one thread form episodes
    DRAIN = 8,          // the ring was emptied after this event
};

TriggerConfig make_config(uint8_t setup) {
    TriggerConfig config;
    config.target_pid = setup & 1U;
    config.vblank_interval_ms = 16.67;
    config.present_threshold_ms = 16.67;
    return config;
}

struct Pipeline {
    explicit Pipeline(uint8_t setup) : recorder(RECORDER_SLOTS, 1'000'000'000ULL), engine(make_config(setup), 1'000'000'000ULL) {}

    FlightRecorder recorder;
    TriggerEngine engine;
    std::atomic<NdjsonWriter*> writer{nullptr};
    std::atomic<uint32_t> compositor{COMPOSITOR};
    EventSink sink{recorder, writer};
    PresentTranslator frames{sink, engine, compositor};
    SystemTranslator system{sink};
};

stt_event read_event(const uint8_t* record, uint64_t previous_ns) {
    stt_event event{};
    std::memcpy(&event, record + 1, sizeof(event));
    const uint8_t control = record[0];
    if ((control & RELATIVE_TIME) != 0) event.ts_ns = previous_ns + (event.ts_ns & 0xFFFFFF);
    if ((control & KNOWN_KIND) != 0) event.kind %= STT_KIND_COMPACT + 1;
    if ((control & FEW_THREADS) != 0) {
        event.pid %= 4;
        event.tid %= 4;
    }
    return event;
}

void check_records(const Pipeline& pipeline, size_t events) {
    const auto records = pipeline.recorder.snapshot(0, UINT64_MAX);
    FUZZ_CHECK(records.size() <= events * 3 + 4 * 64);  // an event never multiplies
    for (const EtwEventRecord& record : records) FUZZ_CHECK(record.duration_us <= KERNEL_SINGLE_EVENT_CAP_US);
}

void check_routine_names() {
    std::vector<DriverSymbolResolver::DriverEntry> table;
    append_routine_names(table);
    for (const auto& entry : table) FUZZ_CHECK(stt_fuzz::is_valid_utf8(entry.name));
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size == 0) return 0;
    const uint8_t setup = data[0];
    const auto pipeline = std::make_unique<Pipeline>(setup);
    constexpr size_t RECORD_BYTES = 1 + sizeof(stt_event);
    uint64_t now_ns = 0;
    size_t events = 0;
    for (size_t at = 1; at + RECORD_BYTES <= size && events < MAX_EVENTS; at += RECORD_BYTES, ++events) {
        const stt_event event = read_event(data + at, now_ns);
        now_ns = event.ts_ns;
        pipeline->frames.on_event(event);
        pipeline->system.on_event(event);
        if ((data[at] & DRAIN) != 0) pipeline->system.flush_episodes(now_ns);
        TriggerInfo trigger{};
        uint64_t from_ns = 0;
        uint64_t to_ns = 0;
        if (pipeline->engine.poll_state(now_ns, trigger, from_ns, to_ns)) pipeline->engine.on_report_completed(now_ns);
    }
    pipeline->system.flush_episodes(UINT64_MAX);
    check_records(*pipeline, events);
    if ((setup & 7U) == 2) check_routine_names();
    return 0;
}
