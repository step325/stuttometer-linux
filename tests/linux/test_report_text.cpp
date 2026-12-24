// Texts of a report made on Linux. The summaries come from the real correlator, so a sentence
// that upstream adds or changes shows up here. The nearest test, tests/test_correlator.cpp,
// pins the Windows wording and must stay as it is.
#include "translator_fixture.hpp"

#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>

#include "linux/capture/routine_names.hpp"
#include "linux/report_text.hpp"
#include "stuttometer/correlator.hpp"
#include "stuttometer/json_reporter.hpp"

using namespace stt_test;

static constexpr uint64_t NOW = 100'000 * MS;

static std::vector<std::string> forbidden_words() {
    std::vector<std::string> words;
    std::ifstream in(STT_WORD_LIST);
    for (std::string line; std::getline(in, line);) words.push_back(line);
    STUTTO_ASSERT(words.size() > 20);
    return words;
}

static void check_wording(const std::string& text) {
    static const std::vector<std::string> words = forbidden_words();
    for (const std::string& word : words) STUTTO_ASSERT_MSG(text.find(word) == std::string::npos, word + " in: " + text);
}

static EtwEventRecord make(EventCategory category, uint32_t dur_us, uint64_t aux, uint32_t flags = 0, uint16_t id = 0) {
    EtwEventRecord record{};
    record.category = static_cast<uint16_t>(category);
    record.qpc_timestamp = NOW - 5 * MS;
    record.duration_us = dur_us;
    record.auxiliary_data = aux;
    record.flags = flags;
    record.event_id = id;
    record.pid = GAME;
    record.tid = RENDER_TID;
    record.cpu_index = 3;
    return record;
}

static ProviderContext all_active() {
    ProviderContext context;
    context.kernel_dpc_active = context.kernel_disk_active = context.kernel_cswitch_active = true;
    context.kernel_pagefault_active = context.kernel_memory_active = true;
    context.user_dxgi_active = context.user_audio_active = context.user_d3d12_active = true;
    context.user_dwm_supported = context.user_vram_paging_supported = false;
    return context;
}

static TriggerInfo frame_trigger(TriggerReason reason = TriggerReason::RELATIVE_SPIKE) {
    TriggerInfo trigger;
    trigger.source = TriggerSource::DXGI_PRESENT_STUTTER;
    trigger.reason = reason;
    trigger.target_pid = GAME;
    trigger.target_tid = RENDER_TID;
    trigger.cpu_index = 3;
    trigger.duration_ms = 100.0;
    trigger.baseline_avg_ms = 16.7;
    trigger.baseline_fps = 60.0;
    trigger.spike_ratio = 6.0;
    trigger.trigger_timestamp_qpc = NOW;
    return trigger;
}

static DiagnosticReport diagnose(const std::vector<EtwEventRecord>& records, const TriggerInfo& trigger = frame_trigger(),
                                 const ProviderContext& context = all_active(), const std::string& tier = "full") {
    const DriverSymbolResolver resolver;
    const CorrelationEngine correlator(resolver, CorrelatorThresholds{});
    CorrelateOptions options;
    options.provider_tier = tier;
    return correlator.correlate(records, trigger, 1'000'000'000ULL, options, context);
}

// Checks every readable text and that nothing a program relies on has changed.
static DiagnosticReport localized(const DiagnosticReport& original) {
    DiagnosticReport report = original;
    localize_report(report);
    STUTTO_ASSERT(report.diagnoses.size() == original.diagnoses.size());
    check_wording(report.attribution_process);
    STUTTO_ASSERT(report.attribution == original.attribution);
    for (size_t i = 0; i < report.diagnoses.size(); ++i) {
        const Diagnosis& item = report.diagnoses[i];
        STUTTO_ASSERT(item.hypothesis == original.diagnoses[i].hypothesis);
        STUTTO_ASSERT(item.confidence == original.diagnoses[i].confidence);
        check_wording(item.summary);
        for (size_t k = 0; k < item.evidence.size(); ++k) {
            STUTTO_ASSERT(item.evidence[k].event_type == original.diagnoses[i].evidence[k].event_type);
            check_wording(item.evidence[k].driver_module);
            check_wording(item.evidence[k].extra_info);
        }
    }
    return report;
}

static void expect(const std::string& hypothesis, const std::vector<EtwEventRecord>& records,
                   const std::string& phrase, const std::string& module,
                   const TriggerInfo& trigger = frame_trigger()) {
    const DiagnosticReport report = localized(diagnose(records, trigger));
    const Diagnosis& top = report.diagnoses.at(0);
    STUTTO_ASSERT_MSG(top.hypothesis == hypothesis, top.hypothesis);
    STUTTO_ASSERT_MSG(top.summary.find(phrase) != std::string::npos, top.summary);
    if (!module.empty()) STUTTO_ASSERT_MSG(top.evidence.at(0).driver_module == module, top.evidence.at(0).driver_module);
    std::cout << "  " << top.summary << "\n";
}

static void test_causes() {
    EtwEventRecord softirq = make(EventCategory::DPC, 4000, 0);
    softirq.payload.routine_addr = softirq_token(1);
    expect("dpc_isr_spike", {softirq}, "softirq/TIMER ran as one soft interrupt for 4.00ms on Core 3", "softirq/TIMER");
    EtwEventRecord irq = make(EventCategory::ISR, 4000, 0);
    irq.payload.routine_addr = irq_token(129, "nvidia");
    expect("dpc_isr_spike", {irq}, "irq/129 nvidia ran as one interrupt handler for 4.00ms", "irq/129 nvidia");

    expect("disk_io_stall", {make(EventCategory::DISK, 90'000, 4096)}, "90.0ms (Read of 4096 bytes)", "block layer");
    expect("disk_io_stall", {make(EventCategory::DISK, 90'000, 0, 0, 1)},
           "90.0ms (sum of the thread's consecutive waits for storage)", "block layer");
    EtwEventRecord preempted = make(EventCategory::CSWITCH, 80'000, 0);
    preempted.payload.cswitch = {77, 70};
    expect("context_switch_interference", {preempted}, "was involuntarily preempted for 80.0ms", "scheduler");
    expect("page_fault_stall", {make(EventCategory::PAGE_FAULT, 90'000, 8192)}, "Major page fault stalled thread 4250",
           "memory management");
    expect("d3d12_shader_pso_compilation_stall",
           {make(EventCategory::D3D12_PSO_CREATE, 60'000, 0, EventFlags::D3D12_COMPUTE_PSO)},
           "Vulkan pipeline creation (shader compilation) took 60.0ms on TID 4250", "Vulkan driver");
    expect("virtual_memory_allocation_stall", {make(EventCategory::MEM_VIRTUAL_ALLOC, 60'000, 256ULL << 20)},
           "page faults mapped in 256.0 MB", "memory management");
    expect("low_memory_working_set_trim_stall", {make(EventCategory::MEM_WORKING_SET_TRIM, 0, 256ULL << 20)},
           "to swap", "memory management");
    expect("physical_memory_allocation_latency", {make(EventCategory::MEM_PHYSICAL_ALLOC, 60'000, 64ULL << 20)},
           "reclaim or compaction", "memory management");
    expect("gpu_pipeline_stall", {}, "frame interval spike (100.0ms, 6.0x spike", "");
    expect("gpu_pipeline_stall", {}, "frame interval (100.0ms", "", frame_trigger(TriggerReason::STATIC_THRESHOLD));
}

static void test_kernel_is_not_process_four() {
    const DiagnosticReport reclaim = localized(diagnose({make(EventCategory::MEM_PHYSICAL_ALLOC, 60'000, 64ULL << 20)}));
    STUTTO_ASSERT(reclaim.attribution_pid == 0);
    STUTTO_ASSERT_MSG(reclaim.attribution_process == "Linux kernel (memory management)", reclaim.attribution_process);
    EtwEventRecord softirq = make(EventCategory::DPC, 4000, 0);
    softirq.payload.routine_addr = softirq_token(1);
    const DiagnosticReport interrupt = localized(diagnose({softirq}));
    STUTTO_ASSERT(interrupt.attribution_pid == 0);
    STUTTO_ASSERT_MSG(interrupt.attribution_process == "softirq/TIMER (kernel)", interrupt.attribution_process);
}

static void test_audio_and_missing_evidence() {
    TriggerInfo audio;
    audio.source = TriggerSource::AUDIO_GLITCH;
    audio.reason = TriggerReason::AUDIO_BUFFER_UNDERRUN;
    audio.glitch_count = 1;
    audio.target_pid = GAME;
    audio.audio_origin_pid = 999'999;
    audio.trigger_timestamp_qpc = NOW;
    EtwEventRecord glitch = make(EventCategory::AUDIO, 0, 48, EventFlags::AUDIO_BUFFER_UNDERRUN, 48);
    glitch.pid = 999'999;
    glitch.qpc_timestamp = NOW;
    const DiagnosticReport report = localized(diagnose({glitch}, audio));
    STUTTO_ASSERT(!report.diagnoses.at(0).evidence.empty());
    STUTTO_ASSERT_MSG(report.diagnoses[0].evidence[0].extra_info.find("ALSA") != std::string::npos,
                      report.diagnoses[0].evidence[0].extra_info);

    // Every combination of missing providers has its own sentence.
    TriggerInfo small = frame_trigger();
    small.duration_ms = 20.0;
    for (const TriggerReason reason : {TriggerReason::RELATIVE_SPIKE, TriggerReason::STATISTICAL_OUTLIER}) {
        small.reason = reason;
        for (unsigned bits = 0; bits < 16; ++bits) {
            ProviderContext context = all_active();
            context.kernel_dpc_active = (bits & 1U) != 0;
            context.kernel_disk_active = (bits & 2U) != 0;
            context.kernel_cswitch_active = (bits & 4U) != 0;
            context.kernel_pagefault_active = (bits & 8U) != 0;
            for (const char* tier : {"minimal", "standard", "full"}) localized(diagnose({}, small, context, tier));
        }
    }
}

// Without a probe shader compilation cannot be seen: a report that blames something by exclusion says so.
static void test_unobserved_pipelines() {
    ProviderContext context = all_active();
    context.user_d3d12_active = context.user_d3d12_supported = false;
    const DiagnosticReport report = localized(diagnose({}, frame_trigger(), context));
    STUTTO_ASSERT(report.diagnoses.at(0).hypothesis == "gpu_pipeline_stall");
    STUTTO_ASSERT_MSG(report.diagnoses[0].summary.find("Shader compilation is not observed") != std::string::npos,
                      report.diagnoses[0].summary);
    const nlohmann::json json = JsonReporter().to_json(report);
    STUTTO_ASSERT(json["environment"]["frame_source"] == "mangohud_log");
    STUTTO_ASSERT(json["configuration"]["active_providers"]["user_d3d12"] == false);
    const DiagnosticReport disk = localized(diagnose({make(EventCategory::DISK, 90'000, 4096)}, frame_trigger(), context));
    STUTTO_ASSERT_MSG(disk.diagnoses.at(0).summary.find("Shader") == std::string::npos, disk.diagnoses[0].summary);
    const DiagnosticReport seen = localized(diagnose({}));
    STUTTO_ASSERT(seen.diagnoses.at(0).summary.find("not observed") == std::string::npos);
}

static void test_outputs() {
    const std::vector<EtwEventRecord> records{make(EventCategory::DPC, 4000, 0), make(EventCategory::DISK, 90'000, 0, 0, 1)};
    DiagnosticReport report = diagnose(records);
    localize_report(report);
    const JsonReporter reporter;
    const nlohmann::json json = reporter.to_json(report);
    STUTTO_ASSERT(json["environment"]["capture_platform"] == "linux" && json["environment"]["frame_source"] == "probe");
    for (const bool redact : {false, true}) {
        std::ostringstream console;
        print_report_summary(reporter, report, console, redact);
        std::string text = console.str();
        for (const char* name : {"dpc_isr_spike", "disk_io_stall"}) STUTTO_ASSERT(text.find(name) != std::string::npos);
        check_wording(text);
    }
    report.provider_context.kernel_dpc_active = report.provider_context.kernel_disk_active = false;
    report.provider_context.kernel_cswitch_active = report.provider_context.kernel_pagefault_active = false;
    std::ostringstream degraded;
    print_report_summary(reporter, report, degraded, false);
    STUTTO_ASSERT(degraded.str().find("DEGRADED") != std::string::npos);
    check_wording(degraded.str());
}

int main() {
    std::cout << "=== Stuttometer Linux report text tests ===\n";
    try {
        test_causes();
        test_kernel_is_not_process_four();
        test_audio_and_missing_evidence();
        test_unobserved_pipelines();
        test_outputs();
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        return 1;
    }
    std::cout << "All tests PASSED.\n";
    return 0;
}
