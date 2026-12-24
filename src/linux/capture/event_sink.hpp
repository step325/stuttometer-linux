#pragma once

// Where translated records go. Called from the ring consumer threads: no allocation, no lock.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string_view>

#include <linux/types.h>

#include "stt_abi.h"
#include "stuttometer/constants.hpp"
#include "stuttometer/event_types.hpp"
#include "stuttometer/flight_recorder.hpp"
#include "stuttometer/ndjson_writer.hpp"

namespace stuttometer::linux_port {

struct EventSink {
    FlightRecorder& recorder;
    const std::atomic<NdjsonWriter*>& writer;

    void emit(const EtwEventRecord& record, RingLane lane) const noexcept {
        recorder.push(record, lane);
        emit_ndjson_only(record);
    }

    void emit_ndjson_only(const EtwEventRecord& record) const noexcept {
        if (NdjsonWriter* target = writer.load(std::memory_order_acquire)) target->push(record);
    }
};

inline uint32_t capped_us(uint64_t ns, uint64_t cap_us = KERNEL_SINGLE_EVENT_CAP_US) noexcept {
    return static_cast<uint32_t>(std::min<uint64_t>(ns / 1000U, cap_us));
}

// The kernel terminates the name, but nothing here depends on it.
inline std::string_view event_name(const stt_event& event) noexcept {
    return {event.name, strnlen(event.name, sizeof(event.name))};
}

// Opcode and event id keep the Windows values, so consumers of the NDJSON stream need no change.
inline EtwEventRecord make_record(const stt_event& event, EventCategory category, uint8_t opcode,
                                  uint16_t event_id) noexcept {
    EtwEventRecord record{};
    record.qpc_timestamp = event.ts_ns;
    record.duration_us = capped_us(event.dur_ns);
    record.pid = event.pid;
    record.tid = event.tid;
    record.category = static_cast<uint16_t>(category);
    record.event_id = event_id;
    record.cpu_index = static_cast<uint8_t>(std::min<uint32_t>(event.cpu, 255U));
    record.opcode = opcode;
    return record;
}

} // namespace stuttometer::linux_port
