// System-ring events to records, and the cause the real correlator derives from them.
// Nearest test: tests/test_correlator.cpp, which builds records by hand and must stay
// platform neutral.
#include "translator_fixture.hpp"

#include "linux/capture/routine_names.hpp"
#include "stuttometer/correlator.hpp"
#include "stuttometer/internal/session_helpers.hpp"

using namespace stt_test;

static constexpr uint64_t TRIGGER_NS = 100'000 * MS;

// Correlates what the fixture recorded for a 100 ms frame of the render thread.
static std::vector<std::string> causes(Fixture& f) {
    f.system.flush_episodes(UINT64_MAX);
    TriggerInfo trigger;
    trigger.source = TriggerSource::DXGI_PRESENT_STUTTER;
    trigger.reason = TriggerReason::RELATIVE_SPIKE;
    trigger.target_pid = GAME;
    trigger.target_tid = RENDER_TID;
    trigger.cpu_index = 3;
    trigger.duration_ms = 100.0;
    trigger.trigger_timestamp_qpc = TRIGGER_NS;
    ProviderContext context;
    context.user_dwm_active = context.user_vram_paging_active = context.user_dxgkrnl_active = false;
    context.user_dwm_supported = context.user_vram_paging_supported = false;
    const DriverSymbolResolver resolver;
    const CorrelationEngine correlator(resolver, CorrelatorThresholds{});
    const auto report = correlator.correlate(f.recorder.snapshot(0, UINT64_MAX), trigger, 1'000'000'000ULL,
                                             CorrelateOptions{}, context);
    std::vector<std::string> names;
    for (const auto& diagnosis : report.diagnoses) names.push_back(diagnosis.hypothesis);
    STUTTO_ASSERT(!names.empty());
    return names;
}

static void resume(Fixture& f, uint64_t off_ns, uint64_t runqueue_ns, __u16 flags,
                   uint64_t ts_ns = TRIGGER_NS - 3 * MS) {
    stt_event event = make_event(STT_KIND_SCHED_IN, ts_ns, off_ns);
    event.a = off_ns;
    event.b = runqueue_ns;
    event.c = 77;
    event.d = 70;
    event.flags = flags;
    f.system.on_event(event);
}

static void test_context_switches() {
    Fixture preempted;
    resume(preempted, 90 * MS, 90 * MS, 0);
    preempted.system.flush_episodes(UINT64_MAX);
    auto seen = preempted.records(EventCategory::CSWITCH);
    STUTTO_ASSERT(seen.size() == 1 && seen[0].duration_us == 90'000 && seen[0].flags == 0);
    STUTTO_ASSERT(seen[0].payload.cswitch.prev_tid == 77 && seen[0].payload.cswitch.prev_pid == 70);
    STUTTO_ASSERT(causes(preempted)[0] == "context_switch_interference");

    // Slept 30 ms, then waited 60 ms for a CPU: the wait is the cause, and it is visible.
    Fixture starved;
    resume(starved, 90 * MS, 60 * MS, STT_F_VOLUNTARY);
    starved.system.flush_episodes(UINT64_MAX);
    seen = starved.records(EventCategory::CSWITCH);
    STUTTO_ASSERT(seen.size() == 2);
    STUTTO_ASSERT(seen[0].duration_us == 30'000 && seen[0].qpc_timestamp == TRIGGER_NS - 63 * MS);
    STUTTO_ASSERT(seen[0].flags == (EventFlags::CSWITCH_VOLUNTARY | EventFlags::CSWITCH_OUT_VOLUNTARY));
    STUTTO_ASSERT(seen[1].duration_us == 60'000 && seen[1].flags == 0);
    STUTTO_ASSERT(causes(starved)[0] == "context_switch_interference");

    Fixture slept;
    resume(slept, 90 * MS, 50'000, STT_F_VOLUNTARY | STT_F_PREV_BLOCKED);
    seen = slept.records(EventCategory::CSWITCH);
    STUTTO_ASSERT(seen.size() == 1 && seen[0].duration_us == 90'000);
    STUTTO_ASSERT(seen[0].flags == (EventFlags::CSWITCH_VOLUNTARY | EventFlags::CSWITCH_OUT_VOLUNTARY));
    STUTTO_ASSERT_MSG(causes(slept)[0] == "gpu_pipeline_stall", causes(slept)[0]);
}

// Measured on a CPU shared with four busy threads: 80 ms lost in slices below the threshold.
static void test_sliced_preemption() {
    Fixture f;
    for (uint64_t i = 0; i < 16; ++i) resume(f, 4'800'000, 4'800'000, 0, TRIGGER_NS - 95 * MS + i * 6 * MS);
    resume(f, 5 * MS, 0, STT_F_VOLUNTARY | STT_F_PREV_BLOCKED, TRIGGER_NS + 5 * MS);  // the next sleep ends it
    const auto seen = f.records(EventCategory::CSWITCH);
    STUTTO_ASSERT(seen.size() == 2);
    STUTTO_ASSERT(seen[0].duration_us == 76'800 && seen[0].qpc_timestamp == TRIGGER_NS - 5 * MS);
    STUTTO_ASSERT(causes(f)[0] == "context_switch_interference");

    Fixture apart;  // 20 ms of work in between: unrelated waits stay separate and small
    for (uint64_t i = 0; i < 4; ++i) resume(apart, 1 * MS, 1 * MS, 0, TRIGGER_NS - (90 - i * 22) * MS);
    STUTTO_ASSERT(causes(apart)[0] == "gpu_pipeline_stall");
    STUTTO_ASSERT(apart.records(EventCategory::CSWITCH).size() == 4);

    Fixture other_threads;
    stt_event event = make_event(STT_KIND_SCHED_IN, TRIGGER_NS - 5 * MS, 3 * MS);
    event.a = event.b = 3 * MS;
    for (uint32_t tid = 1; tid <= 100; ++tid) {
        event.tid = tid;
        other_threads.system.on_event(event);
    }
    other_threads.system.flush_episodes(UINT64_MAX);
    STUTTO_ASSERT(other_threads.records(EventCategory::CSWITCH).size() == 100);
}

static void test_interrupts() {
    Fixture f;
    stt_event softirq = make_event(STT_KIND_SOFTIRQ, TRIGGER_NS - 2 * MS, 40 * MS);
    softirq.c = 3;
    f.system.on_event(softirq);
    stt_event hardirq = make_event(STT_KIND_HARDIRQ, TRIGGER_NS - 60 * MS, 1 * MS);
    hardirq.c = 129;
    std::memcpy(hardirq.name, "nvidia", 7);
    hardirq.cpu = 300;
    f.system.on_event(hardirq);
    const auto dpc = f.records(EventCategory::DPC);
    const auto isr = f.records(EventCategory::ISR);
    STUTTO_ASSERT(dpc.size() == 1 && dpc[0].opcode == 68 && dpc[0].payload.routine_addr == softirq_token(3));
    STUTTO_ASSERT(isr.size() == 1 && isr[0].opcode == 67 && isr[0].cpu_index == 255);
    STUTTO_ASSERT(DriverSymbolResolver().resolve_driver_name(isr[0].payload.routine_addr) == "irq/129 nvidia");
    STUTTO_ASSERT(causes(f)[0] == "dpc_isr_spike");
}

static void test_disk_and_faults() {
    Fixture disk;
    stt_event io = make_event(STT_KIND_BLOCK_IO, TRIGGER_NS - 2 * MS, 95 * MS);
    io.a = 123456;
    io.b = 1 << 20;
    io.c = 0x10300002;
    disk.system.on_event(io);
    io.flags = STT_F_WRITE;
    io.dur_ns = 60'000 * MS;
    io.ts_ns = 1 * MS;
    disk.system.on_event(io);
    const auto seen = disk.records(EventCategory::DISK);
    STUTTO_ASSERT(seen.size() == 2);
    STUTTO_ASSERT(seen[0].opcode == 11 && seen[0].flags == EventFlags::DISK_IS_WRITE);
    STUTTO_ASSERT(seen[0].duration_us == DISK_SINGLE_EVENT_CAP_US);
    STUTTO_ASSERT(seen[1].opcode == 10 && seen[1].flags == 0 && seen[1].auxiliary_data == 1 << 20);
    STUTTO_ASSERT((seen[1].payload.file_key >> 48) == 0x5354);
    STUTTO_ASSERT(causes(disk)[0] == "disk_io_stall");

    Fixture fault;
    stt_event major = make_event(STT_KIND_MAJOR_FAULT, TRIGGER_NS - 2 * MS, 90 * MS);
    major.b = 4096;
    fault.system.on_event(major);
    fault.system.flush_episodes(UINT64_MAX);
    const auto faults = fault.records(EventCategory::PAGE_FAULT);
    STUTTO_ASSERT(faults.size() == 1 && faults[0].opcode == 32 && faults[0].auxiliary_data == 4096);
    STUTTO_ASSERT(causes(fault)[0] == "page_fault_stall");
}

// 100 ms made of waits that are each far below the thresholds.
static void test_many_short_waits() {
    Fixture mapped;
    stt_event fault = make_event(STT_KIND_MAJOR_FAULT, 0, 80'000);
    fault.b = 4096;
    for (uint64_t i = 0; i < 900; ++i) {
        fault.ts_ns = TRIGGER_NS - 92 * MS + i * 100'000;
        mapped.system.on_event(fault);
        mapped.system.flush_episodes(fault.ts_ns);
    }
    mapped.system.flush_episodes(TRIGGER_NS + 10 * MS);
    const auto faults = mapped.records(EventCategory::PAGE_FAULT);
    STUTTO_ASSERT(faults.size() == 1 && faults[0].duration_us == 72'000 && faults[0].auxiliary_data == 900 * 4096);
    STUTTO_ASSERT(causes(mapped)[0] == "page_fault_stall");

    Fixture reads;
    for (uint64_t i = 0; i < 180; ++i) {
        resume(reads, 400'000, 0, STT_F_VOLUNTARY | STT_F_IOWAIT | STT_F_PREV_BLOCKED, TRIGGER_NS - 92 * MS + i * 500'000);
    }
    reads.system.flush_episodes(TRIGGER_NS + 10 * MS);
    const auto disk = reads.records(EventCategory::DISK);
    STUTTO_ASSERT(disk.size() == 1 && disk[0].duration_us == 72'000 && disk[0].event_id == 1);
    STUTTO_ASSERT(disk[0].pid == GAME && disk[0].tid == RENDER_TID);
    STUTTO_ASSERT(reads.records(EventCategory::CSWITCH).empty());  // too short to report one by one
    STUTTO_ASSERT(causes(reads)[0] == "disk_io_stall");

    // On a busy system the reader queues for a CPU between two waits: still one stall. In pieces
    // below 40 ms each it would leave room for a GPU stall, which is a cause by exclusion.
    const auto read_with_pauses = [](Fixture& f, uint64_t pause_ns) {
        for (uint64_t i = 0; i < 5; ++i) {
            resume(f, 13 * MS, 0, STT_F_VOLUNTARY | STT_F_IOWAIT | STT_F_PREV_BLOCKED,
                   TRIGGER_NS - 3 * MS - (4 - i) * (13 * MS + pause_ns));
        }
        f.system.flush_episodes(TRIGGER_NS + 10 * MS);
        return f.records(EventCategory::DISK);
    };
    Fixture busy;
    const auto one = read_with_pauses(busy, 5 * MS);
    STUTTO_ASSERT_MSG(one.size() == 1 && one[0].duration_us == 65'000, std::to_string(one.size()) + " records");
    const auto listed = causes(busy);
    STUTTO_ASSERT(listed[0] == "disk_io_stall");
    STUTTO_ASSERT(std::find(listed.begin(), listed.end(), "gpu_pipeline_stall") == listed.end());
    Fixture calm;  // separate reads stay separate
    STUTTO_ASSERT(read_with_pauses(calm, 8 * MS).size() == 5);
}

// A major fault sleeps for storage: that time belongs to the fault, not to a read call as well.
static void test_fault_waits_count_once() {
    Fixture f;
    stt_event fault = make_event(STT_KIND_MAJOR_FAULT, 0, 450'000);
    fault.b = 4096;
    for (uint64_t i = 0; i < 180; ++i) {
        const uint64_t end_ns = TRIGGER_NS - 92 * MS + i * 500'000;
        resume(f, 400'000, 0, STT_F_VOLUNTARY | STT_F_IOWAIT | STT_F_PREV_BLOCKED, end_ns - 20'000);
        fault.ts_ns = end_ns;
        f.system.on_event(fault);
    }
    // A read call in the same episode still counts.
    resume(f, 1'500'000, 0, STT_F_VOLUNTARY | STT_F_IOWAIT | STT_F_PREV_BLOCKED, TRIGGER_NS - 1 * MS);
    f.system.flush_episodes(TRIGGER_NS + 10 * MS);
    const auto disk = f.records(EventCategory::DISK);
    STUTTO_ASSERT(disk.size() == 1 && disk[0].duration_us == 1'500);
    STUTTO_ASSERT(f.records(EventCategory::PAGE_FAULT)[0].duration_us == 81'000);
    STUTTO_ASSERT_MSG(causes(f)[0] == "page_fault_stall", causes(f)[0]);
}

static void grow(Fixture& f, uint64_t ts_ns, uint64_t dur_ns, uint32_t tid = RENDER_TID) {
    stt_event event = make_event(STT_KIND_ANON_GROWTH, ts_ns, dur_ns);
    event.b = 4 << 20;
    event.tid = tid;
    f.system.on_event(event);
}

static void test_allocation_bursts() {
    Fixture f;
    for (uint64_t i = 0; i < 16; ++i) grow(f, TRIGGER_NS - 80 * MS + i * 5 * MS, 4 * MS);
    f.system.flush_episodes(TRIGGER_NS - 1 * MS);  // the last chunk is younger than the gap
    STUTTO_ASSERT(f.records(EventCategory::MEM_VIRTUAL_ALLOC).empty());
    f.system.flush_episodes(TRIGGER_NS + 20 * MS);
    const auto merged = f.records(EventCategory::MEM_VIRTUAL_ALLOC);
    STUTTO_ASSERT(merged.size() == 1 && merged[0].auxiliary_data == 64ULL << 20);
    STUTTO_ASSERT(merged[0].duration_us == 64'000 && merged[0].flags == EventFlags::MEM_ALLOC_COMMIT);
    STUTTO_ASSERT(causes(f)[0] == "virtual_memory_allocation_stall");

    Fixture cheap;  // much memory, no time: not a stall
    grow(cheap, TRIGGER_NS - 30 * MS, 100'000);
    cheap.system.flush_episodes(UINT64_MAX);
    STUTTO_ASSERT(cheap.records(EventCategory::MEM_VIRTUAL_ALLOC).empty());

    Fixture split;  // a pause separates bursts, threads never mix, a full table loses nothing
    grow(split, 1000 * MS, 2 * MS);
    grow(split, 1050 * MS, 2 * MS);
    for (uint32_t tid = 1; tid <= 200; ++tid) grow(split, 2000 * MS + tid, 2 * MS, tid);
    split.system.flush_episodes(UINT64_MAX);
    STUTTO_ASSERT(split.records(EventCategory::MEM_VIRTUAL_ALLOC).size() == 202);

    Fixture endless;  // reported while it goes on
    for (uint64_t i = 0; i < 40; ++i) {
        grow(endless, (1000 + 5 * i) * MS, 4 * MS);
        endless.system.flush_episodes((1000 + 5 * i) * MS);
    }
    STUTTO_ASSERT(!endless.records(EventCategory::MEM_VIRTUAL_ALLOC).empty());
}

static void test_physical_memory() {
    Fixture f;
    stt_event reclaim = make_event(STT_KIND_RECLAIM, TRIGGER_NS - 2 * MS, 70 * MS);
    reclaim.b = 8 << 20;
    f.system.on_event(reclaim);
    stt_event compact = make_event(STT_KIND_COMPACT, TRIGGER_NS - 1 * MS, 5 * MS);
    f.system.on_event(compact);
    const auto seen = f.records(EventCategory::MEM_PHYSICAL_ALLOC);
    STUTTO_ASSERT(seen.size() == 2 && seen[0].event_id == 10 && seen[1].event_id == 11);
    STUTTO_ASSERT(seen[0].duration_us == 70'000 && seen[0].flags == EventFlags::MEM_PHYSICAL_CONTIGUOUS);
    STUTTO_ASSERT_MSG(causes(f)[0].find("physical") != std::string::npos, causes(f)[0]);
}

static void test_platform_configuration() {
    const auto full = session_helpers::make_etw_config("full", true);
    STUTTO_ASSERT(full.enable_kernel_cswitch && full.enable_kernel_dpc && full.enable_d3d12);
    STUTTO_ASSERT(!full.enable_dxgkrnl && !full.enable_dwm_core && !full.enable_antimalware);
    ProviderStatus status;
    const auto context = session_helpers::build_provider_context(true, true, status, full);
    STUTTO_ASSERT(!context.user_dwm_supported && !context.user_vram_paging_supported && context.user_d3d12_supported);

    // Without probes only the pipelines go missing.
    select_frame_source(FrameSource::MANGOHUD_LOG);
    const auto by_log = session_helpers::make_etw_config("full", true);
    const auto log_context = session_helpers::build_provider_context(true, true, status, by_log);
    select_frame_source(FrameSource::PROBE);
    STUTTO_ASSERT(!by_log.enable_d3d12 && by_log.enable_dxgi && by_log.enable_kernel_cswitch && by_log.enable_kernel_memory);
    STUTTO_ASSERT(!log_context.user_d3d12_supported);
}

int main() {
    std::cout << "=== Stuttometer Linux system translator tests ===\n";
    try {
        test_context_switches();
        test_sliced_preemption();
        test_interrupts();
        test_disk_and_faults();
        test_many_short_waits();
        test_fault_waits_count_once();
        test_allocation_bursts();
        test_physical_memory();
        test_platform_configuration();
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        return 1;
    }
    std::cout << "All tests PASSED.\n";
    return 0;
}
