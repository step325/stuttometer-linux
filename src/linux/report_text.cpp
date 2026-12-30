#include "linux/report_text.hpp"

#include <algorithm>
#include <sstream>

#include "stuttometer/internal/platform_text.hpp"
#include "stuttometer/linux/frame_source.hpp"
#include "stuttometer/privilege_utils.hpp"

namespace stuttometer::linux_port {

namespace {

struct Phrase {
    std::string_view from;
    std::string_view to;
};

// Applied in order, so a phrase comes before the shorter ones it contains.
constexpr Phrase PHRASES[] = {
    // Interrupts
    {" executed a single DPC routine for ", " ran as one soft interrupt for "},
    {" executed a single ISR routine for ", " ran as one interrupt handler for "},
    // Disk. Zero bytes marks a thread that waited, not a request.
    {"(Read of 0 bytes)", "(sum of the thread's consecutive waits for storage)"},
    // Page faults
    {"Hard page fault stalled", "Major page fault stalled"},
    {"Working set pressure or memory-mapped file I/O", "Memory pressure or a memory-mapped file"},
    {"(hard fault)", "(major faults)"},
    // Pipelines
    {"Direct3D 12 Pipeline State Object (PSO) or shader compilation stall detected taking ",
     "Vulkan pipeline creation (shader compilation) took "},
    {"Compute/DXR State Object (", "Compute pipeline ("},
    {"Graphics PSO (", "Graphics pipeline ("},
    // Memory
    {"Synchronous virtual memory allocation stall detected for ", "First use of newly allocated memory stalled "},
    {" committing ", ": page faults mapped in "},
    {" MB of virtual address space ", " MB "},
    {"Committed ", "Mapped in "},
    {"OS working set trim and memory out-swap detected under system memory pressure for ",
     "Under memory pressure the kernel moved memory to swap for "},
    {" (trimmed ", " ("},
    {"Subsequent page touches will cause hard page fault stalls.", "Using it again causes major page faults."},
    {"Trimmed ", "Swapped out "},
    {"Kernel contiguous physical memory or MDL allocation stalled execution for ",
     "Direct memory reclaim or compaction stalled a thread for "},
    {"ms (allocated ", "ms ("},
    {"Physical alloc: ", "Reclaim or compaction: "},
    // Frames
    {"DXGI Present relative spike", "frame interval spike"},
    {"DXGI Present execution latency", "frame interval"},
    {"; in games using it, DirectStorage decompression can also contend", ""},
    // Which probes were active
    {"No software driver DPC/ISR, disk,", "No interrupt, disk,"},
    {"No decisive kernel-level driver DPC, disk stall,", "No decisive interrupt, disk stall,"},
    {"Kernel ETW session inactive", "System event probes inactive"},
    {"(kernel DPC/ISR", "(interrupts"},
    {"CSwitch: ", "Context switches: "},
    {"DPC/ISR", "Interrupts"},
};

constexpr std::string_view GPU_HINT =
    "Common causes that are not faults: idle or event-driven presentation, focus or window mode changes, shader "
    "compilation.";

void replace_all(std::string& text, std::string_view from, std::string_view to) {
    for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
}

void rewrite(std::string& text) {
    for (const Phrase& phrase : PHRASES) replace_all(text, phrase.from, phrase.to);
}

std::string audio_process(uint32_t pid) {
    const std::string name = pid != 0 ? get_process_name_by_pid(pid) : std::string();
    return name.empty() ? "sound server" : name;
}

std::string localized_module(const EvidenceItem& item) {
    const std::string& module = item.driver_module;
    if (module == "storport.sys / disk.sys") return "block layer";
    if (module == "d3d12.dll") return "Vulkan driver";
    if (module == "audiodg.exe") return audio_process(item.pid);
    if (module == "ntoskrnl.exe / mm") return "memory management";
    if (module != "ntoskrnl.exe") return module;
    if (item.event_type == "CSWITCH") return "scheduler";
    return item.event_type == "THERMAL_THROTTLE" ? "processor" : "memory management";
}

// These two causes are named because no other was seen, and one kind could not be seen.
void add_unobserved_pipelines(Diagnosis& item) {
    if (item.hypothesis != "gpu_pipeline_stall" && item.hypothesis != "unprofiled_hardware_or_smi_stall") return;
    const bool is_kernel = selected_frame_source() == FrameSource::KERNEL;
    item.summary += std::string(" Shader compilation is not observed when the frames come from the ") +
                    (is_kernel ? "kernel" : "MangoHud log") + ": it may be the cause.";
}

void localize_evidence(EvidenceItem& item) {
    item.driver_module = localized_module(item);
    if (item.event_type == "GPU_PIPELINE_STALL") {
        item.extra_info = GPU_HINT;
    } else if (item.event_type == "AUDIO_GLITCH") {
        item.extra_info = "ALSA playback buffer ran empty";
    } else if (item.event_type == "DISK" && item.extra_info == "0 bytes") {
        item.extra_info = "consecutive waits of one thread, size unknown";
    } else if (item.event_type == "MEM_VIRTUAL_ALLOC") {
        item.extra_info.erase(std::min(item.extra_info.find(" (Base "), item.extra_info.size()));
    }
    rewrite(item.extra_info);
}

// The kernel is process 4 on Windows. Here a real process may have that number, so only the
// names that stand for the kernel lose it.
void localize_attribution(DiagnosticReport& report) {
    constexpr std::string_view SYSTEM_SUFFIX = " (System)";
    std::string& process = report.attribution_process;
    if (process.ends_with(SYSTEM_SUFFIX)) {
        process.replace(process.size() - SYSTEM_SUFFIX.size(), SYSTEM_SUFFIX.size(), " (kernel)");
    } else if (process == "System (unresolved driver)") {
        process = "Linux kernel (unresolved source)";
    } else if (process == "NT Kernel (System Memory Manager)") {
        process = "Linux kernel (memory management)";
    } else if (process == "External D3D12 Process") {
        process = "Another process";
        return;
    } else if (process != "System Disk I/O") {
        return;
    }
    report.attribution_pid = 0;
}

// Translates the code that follows the prefix, up to the separator.
bool translate_code(std::string& line, std::string_view prefix, std::string_view separator) {
    if (!line.starts_with(prefix)) return false;
    const size_t end = line.find(separator, prefix.size());
    if (end == std::string::npos) return false;
    const size_t length = end - prefix.size();
    line.replace(prefix.size(), length, platform_text(std::string_view(line).substr(prefix.size(), length)));
    return true;
}

} // namespace

void localize_report(DiagnosticReport& report) {
    for (Diagnosis& item : report.diagnoses) {
        if (item.hypothesis == "dpc_isr_spike") replace_all(item.summary, "Driver ", "");
        rewrite(item.summary);
        for (EvidenceItem& evidence : item.evidence) localize_evidence(evidence);
        if (!report.provider_context.user_d3d12_supported) add_unobserved_pipelines(item);
    }
    localize_attribution(report);
}

std::string localize_console_summary(std::string_view text) {
    constexpr std::string_view LOSS = ", Upstream ETW Loss: ";
    std::string result;
    while (!text.empty()) {
        const size_t length = std::min(text.find('\n'), text.size() - 1) + 1;
        std::string line(platform_text(text.substr(0, length)));  // whole lines first: the warnings
        text.remove_prefix(length);
        if (!translate_code(line, " Trigger Source : ", " (") && !translate_code(line, "       - ", ": ") &&
            line.starts_with(" Captured Events: ")) {
            replace_all(line, LOSS, platform_text(LOSS));
        }
        result += line;
    }
    return result;
}

void print_report_summary(const JsonReporter& reporter, const DiagnosticReport& report, std::ostream& out, bool redact) {
    std::ostringstream text;
    reporter.print_console_summary(report, text, redact);
    out << localize_console_summary(text.str());
}

} // namespace stuttometer::linux_port
