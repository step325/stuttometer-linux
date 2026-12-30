#include "linux/capture/system_translator.hpp"

#include <utility>

#include "linux/capture/routine_names.hpp"
#include "stuttometer/internal/etw_kernel_opcodes.hpp"

namespace stuttometer::linux_port {

namespace {

constexpr uint64_t MIN_RUNQUEUE_NS = 200'000;       // shorter waits stay part of the sleep
constexpr uint64_t GROWTH_GAP_NS = 10'000'000;      // chunks closer than this are one burst
constexpr uint64_t MIN_GROWTH_FAULT_NS = 1'000'000;
constexpr uint64_t FAULT_GAP_NS = 2'000'000;       // a thread that reads page after page
constexpr uint64_t MIN_SLEEP_NS = 1'000'000;       // shorter sleeps matter only as storage waits
constexpr uint64_t PREEMPTION_GAP_NS = 6'000'000;   // about two scheduler slices
constexpr uint64_t IO_WAIT_GAP_NS = PREEMPTION_GAP_NS; // between two reads the thread may queue for a CPU
constexpr uint64_t EPISODE_MAX_SPAN_NS = 100'000'000; // report a long episode while it is still useful
constexpr uint16_t THREAD_IO_WAIT_ID = 1;           // a DISK record about a thread, not a request
constexpr uint16_t MDL_ALLOCATION_ID = 10;
constexpr uint16_t CONTIGUOUS_ALLOCATION_ID = 11;

// Device and sector or inode in 40 bits: enough to group records, useless as an address.
uint64_t object_token(RoutineKind kind, uint32_t device, uint64_t object) noexcept {
    return make_token(kind, (static_cast<uint64_t>(device) << 28) ^ object);
}

} // namespace

void SystemTranslator::on_event(const stt_event& event) noexcept {
    switch (event.kind) {
        case STT_KIND_SOFTIRQ: return on_softirq(event);
        case STT_KIND_HARDIRQ: return on_hardirq(event);
        case STT_KIND_SCHED_IN: return on_resume(event);
        case STT_KIND_BLOCK_IO: return on_block_io(event);
        case STT_KIND_MAJOR_FAULT: return on_major_fault(event);
        case STT_KIND_ANON_GROWTH: return on_growth(event);
        case STT_KIND_RECLAIM:
        case STT_KIND_COMPACT: return on_physical_stall(event);
        default: return;
    }
}

void SystemTranslator::on_softirq(const stt_event& event) noexcept {
    EtwEventRecord record = make_record(event, EventCategory::DPC, KERNEL_OPCODE_DPC, 0);
    record.payload.routine_addr = record.auxiliary_data = softirq_token(event.c);
    sink_.emit(record, RingLane::KERNEL);
}

void SystemTranslator::on_hardirq(const stt_event& event) noexcept {
    EtwEventRecord record = make_record(event, EventCategory::ISR, KERNEL_OPCODE_ISR_CLASSIC, 0);
    record.payload.routine_addr = record.auxiliary_data = irq_token(event.c, event_name(event));
    sink_.emit(record, RingLane::KERNEL);
}

// A thread that slept, woke and then waited for a CPU was held up twice, for different
// reasons. Windows reports one interval; two records keep the causes apart.
//
// Linux shares a contended CPU in slices of a few milliseconds, each below the 5 ms threshold of
// the correlator. Waits separated only by short runs are therefore reported as one, with their sum.
void SystemTranslator::on_resume(const stt_event& event) noexcept {
    const bool slept = (event.flags & STT_F_VOLUNTARY) != 0;
    const bool waited = !slept || event.b >= MIN_RUNQUEUE_NS;
    if ((event.flags & STT_F_IOWAIT) != 0) {
        stt_event wait = event;
        wait.dur_ns = event.a - std::min<uint64_t>(event.b, event.a);
        wait.ts_ns = event.ts_ns - (event.a - wait.dur_ns);
        extend(io_waits_, wait, IO_WAIT_GAP_NS, &SystemTranslator::finish_io_wait);
        if (event.a < MIN_SLEEP_NS) return;
    }
    if (slept) {
        for (Episode& episode : preemptions_) {
            if (episode.active && episode.last.tid == event.tid) finish_preemption(episode);
        }
        EtwEventRecord sleep = make_record(event, EventCategory::CSWITCH, KERNEL_OPCODE_CSWITCH, 0);
        const uint64_t runqueue_ns = waited ? std::min<uint64_t>(event.b, event.a) : 0;
        sleep.qpc_timestamp = event.ts_ns - runqueue_ns;
        sleep.duration_us = capped_us(event.a - runqueue_ns);
        sleep.payload.cswitch = {event.d, event.c};
        sleep.flags = EventFlags::CSWITCH_VOLUNTARY;
        // Only the record at the real switch time may say that prev left the CPU against its will.
        if (waited || (event.flags & STT_F_PREV_BLOCKED) != 0) sleep.flags |= EventFlags::CSWITCH_OUT_VOLUNTARY;
        sink_.emit(sleep, RingLane::KERNEL);
    }
    if (waited) {
        stt_event wait = event;
        wait.dur_ns = event.b;
        extend(preemptions_, wait, PREEMPTION_GAP_NS, &SystemTranslator::finish_preemption);
    }
}

void SystemTranslator::finish_preemption(Episode& episode) noexcept {
    const stt_event& last = episode.last;
    EtwEventRecord record = make_record(last, EventCategory::CSWITCH, KERNEL_OPCODE_CSWITCH, 0);
    record.duration_us = capped_us(episode.total_ns);
    record.payload.cswitch = {last.d, last.c};
    record.flags = (last.flags & STT_F_PREV_BLOCKED) != 0 ? EventFlags::CSWITCH_OUT_VOLUNTARY : EventFlags::NONE;
    sink_.emit(record, RingLane::KERNEL);
    episode = Episode{};
}

void SystemTranslator::on_block_io(const stt_event& event) noexcept {
    const bool is_write = (event.flags & STT_F_WRITE) != 0;
    const uint8_t opcode = is_write ? KERNEL_OPCODE_DISK_WRITE : KERNEL_OPCODE_DISK_READ;
    EtwEventRecord record = make_record(event, EventCategory::DISK, opcode, 0);
    record.duration_us = capped_us(event.dur_ns, DISK_SINGLE_EVENT_CAP_US);
    record.payload.file_key = object_token(RoutineKind::DISK, event.c, event.a);
    record.auxiliary_data = event.b;
    record.flags = is_write ? EventFlags::DISK_IS_WRITE : EventFlags::NONE;
    sink_.emit(record, RingLane::KERNEL);
}

void SystemTranslator::on_major_fault(const stt_event& event) noexcept {
    // The fault slept for storage and that sleep was reported just before: count it once.
    for (Episode& wait : io_waits_) {
        if (!wait.active || wait.last.tid != event.tid || wait.last.ts_ns + event.dur_ns < event.ts_ns) continue;
        wait.total_ns -= std::min<uint64_t>(wait.last.dur_ns, wait.total_ns);
        wait.last.dur_ns = 0;
    }
    extend(faults_, event, FAULT_GAP_NS, &SystemTranslator::finish_faults);
}

// Reading a mapped file page by page costs little per fault and much in total.
void SystemTranslator::finish_faults(Episode& episode) noexcept {
    EtwEventRecord record = make_record(episode.last, EventCategory::PAGE_FAULT, KERNEL_OPCODE_HARDFAULT, 0);
    record.duration_us = capped_us(episode.total_ns);
    record.payload.file_key = object_token(RoutineKind::FILE, episode.last.c, episode.last.a);
    record.auxiliary_data = episode.total_bytes;
    sink_.emit(record, RingLane::KERNEL);
    episode = Episode{};
}

// How long the thread itself stood still for storage. Requests are reported on their own, but
// many quick ones add up, and with dm-crypt or btrfs a kernel worker submits them.
void SystemTranslator::finish_io_wait(Episode& episode) noexcept {
    if (episode.total_ns >= MIN_SLEEP_NS) {
        auto record = make_record(episode.last, EventCategory::DISK, KERNEL_OPCODE_DISK_READ, THREAD_IO_WAIT_ID);
        record.duration_us = capped_us(episode.total_ns, DISK_SINGLE_EVENT_CAP_US);
        sink_.emit(record, RingLane::KERNEL);
    }
    episode = Episode{};
}

void SystemTranslator::on_physical_stall(const stt_event& event) noexcept {
    const uint16_t id = event.kind == STT_KIND_COMPACT ? CONTIGUOUS_ALLOCATION_ID : MDL_ALLOCATION_ID;
    EtwEventRecord record = make_record(event, EventCategory::MEM_PHYSICAL_ALLOC, 0, id);
    record.auxiliary_data = event.b;
    record.flags = EventFlags::MEM_PHYSICAL_CONTIGUOUS;
    sink_.emit(record, RingLane::USER);
}

// Uses the episode of the thread, else a free slot, else the oldest one (reported early, never lost).
void SystemTranslator::extend(EpisodeTable& table, const stt_event& event, uint64_t gap_ns, Finish finish) noexcept {
    const uint64_t begin_ns = event.ts_ns - std::min<uint64_t>(event.dur_ns, event.ts_ns);
    Episode* slot = &table[0];
    for (Episode& episode : table) {
        if (episode.active && episode.last.tid == event.tid) {
            slot = &episode;
            break;
        }
        if (slot->active && (!episode.active || episode.last.ts_ns < slot->last.ts_ns)) slot = &episode;
    }
    const bool continues = slot->active && slot->last.tid == event.tid && begin_ns <= slot->last.ts_ns + gap_ns;
    if (slot->active && !continues) (this->*finish)(*slot);
    if (!std::exchange(slot->active, true)) slot->start_ns = begin_ns;
    slot->last = event;
    slot->total_ns += event.dur_ns;
    slot->total_bytes += event.b;
}

void SystemTranslator::flush(EpisodeTable& table, uint64_t now_ns, uint64_t gap_ns, Finish finish) noexcept {
    for (Episode& episode : table) {
        if (!episode.active) continue;
        const bool ended = now_ns > episode.last.ts_ns + gap_ns;
        if (ended || now_ns > episode.start_ns + EPISODE_MAX_SPAN_NS) (this->*finish)(episode);
    }
}

void SystemTranslator::close(EpisodeTable& table, uint64_t until_ns, Finish finish) noexcept {
    for (Episode& episode : table) {
        if (!episode.active || episode.start_ns >= until_ns) continue;
        // What came after the limit is taken off the sum: it belongs to a later report.
        const uint64_t beyond_ns = episode.last.ts_ns - std::min<uint64_t>(episode.last.ts_ns, until_ns);
        episode.last.ts_ns -= beyond_ns;
        episode.total_ns -= std::min(beyond_ns, episode.total_ns);
        (this->*finish)(episode);
    }
}

void SystemTranslator::on_growth(const stt_event& event) noexcept {
    extend(growths_, event, GROWTH_GAP_NS, &SystemTranslator::finish_growth);
}

void SystemTranslator::finish_growth(Episode& episode) noexcept {
    if (episode.total_ns >= MIN_GROWTH_FAULT_NS) {
        auto record = make_record(episode.last, EventCategory::MEM_VIRTUAL_ALLOC, KERNEL_OPCODE_VIRTUAL_ALLOC, 0);
        record.duration_us = capped_us(episode.total_ns);
        record.auxiliary_data = episode.total_bytes;
        record.flags = EventFlags::MEM_ALLOC_COMMIT;
        sink_.emit(record, RingLane::KERNEL);
    }
    episode = Episode{};
}

void SystemTranslator::flush_episodes(uint64_t now_ns) noexcept {
    flush(growths_, now_ns, GROWTH_GAP_NS, &SystemTranslator::finish_growth);
    flush(faults_, now_ns, FAULT_GAP_NS, &SystemTranslator::finish_faults);
    flush(io_waits_, now_ns, IO_WAIT_GAP_NS, &SystemTranslator::finish_io_wait);
    flush(preemptions_, now_ns, PREEMPTION_GAP_NS, &SystemTranslator::finish_preemption);
}

void SystemTranslator::close_episodes(uint64_t until_ns) noexcept {
    close(growths_, until_ns, &SystemTranslator::finish_growth);
    close(faults_, until_ns, &SystemTranslator::finish_faults);
    close(io_waits_, until_ns, &SystemTranslator::finish_io_wait);
    close(preemptions_, until_ns, &SystemTranslator::finish_preemption);
}

} // namespace stuttometer::linux_port
