// Linux wording of the messages that main.cpp and json_reporter.cpp print.
#include "stuttometer/internal/platform_text.hpp"

#include <algorithm>
#include <array>

namespace stuttometer {

namespace {

struct Translation {
    std::string_view windows;
    std::string_view linux_text;
};

constexpr Translation TRANSLATIONS[] = {
    // main.cpp
    {" (Elevated Mode)...\n", " for Linux...\n"},
    {"error: [STUTTOMETER] Failed to start ETW sessions.", "error: [STUTTOMETER] Failed to start the capture."},
    {"warn: [STUTTOMETER] Running in DEGRADED USER-ONLY mode (Kernel ETW session unavailable",
     "warn: [STUTTOMETER] Running in DEGRADED FRAMES-ONLY mode (system event probes unavailable"},
    {"). DPC/ISR, Disk I/O, Context Switch, and Page Fault tracking disabled. Run --self-check for diagnostics.\n",
     "). Interrupts, disk I/O, context switches and page faults are not tracked. Run --self-check for diagnostics.\n"},
    {"warn: [STUTTOMETER] Running in DEGRADED KERNEL-ONLY mode (User DXGI/Audio session unavailable",
     "warn: [STUTTOMETER] Running in DEGRADED SYSTEM-ONLY mode (frame and audio probes unavailable"},
    {"DXGI", "Frame"},
    {"Kernel DPC/ISR", "Interrupt"},
    {"Kernel Disk I/O", "Disk I/O"},
    {"Kernel Context Switch", "Context switch"},
    {"Kernel Page Fault", "Page fault"},
    {"Processor Power", "Thermal throttling"},
    {"Direct3D 12", "Vulkan pipeline"},
    {"Kernel Memory", "Memory pressure"},
    {"Kernel Process", "Process start and exit"},
    {"warn: [STUTTOMETER] Kernel ETW consumer stopped unexpectedly; ",
     "warn: [STUTTOMETER] The system event reader stopped unexpectedly; "},
    {"continuing in DEGRADED USER-ONLY mode (DPC/ISR, Disk I/O, Context Switch, and Page Fault disabled).\n",
     "continuing in DEGRADED FRAMES-ONLY mode (no interrupts, disk I/O, context switches or page faults).\n"},
    {"warn: [STUTTOMETER] User ETW consumer stopped unexpectedly; ",
     "warn: [STUTTOMETER] The frame event reader stopped unexpectedly; "},
    {"continuing in DEGRADED KERNEL-ONLY mode (DXGI Present, Audio, DxgKrnl, and DWM disabled).\n",
     "continuing in DEGRADED SYSTEM-ONLY mode (no frames, pipelines or audio).\n"},
    {"error: [STUTTOMETER] All active ETW trace consumers terminated unexpectedly. Stopping monitoring.\n",
     "error: [STUTTOMETER] All event readers stopped unexpectedly. Stopping.\n"},
    // cli_parser.cpp
    {"[STUTTOMETER] Warning: --dump-events writes raw unredacted ETW event records; ",
     "[STUTTOMETER] Warning: --dump-events writes raw unredacted event records; "},
    // json_reporter.cpp: identifiers shown on the console. Files keep the identifiers.
    {"DXGI_PRESENT_STUTTER", "FRAME_INTERVAL"},
    {"DPC", "Soft interrupt"},
    {"ISR", "Interrupt"},
    {"DISK", "Storage"},
    {"CSWITCH", "Context switch"},
    {"PAGE_FAULT", "Page fault"},
    {"D3D12_PSO", "Vulkan pipeline"},
    {"GPU_PIPELINE_STALL", "GPU"},
    {"MEM_VIRTUAL_ALLOC", "New memory"},
    {"MEM_WORKING_SET_TRIM", "Swap"},
    {"MEM_PHYSICAL_ALLOC", "Memory reclaim"},
    {", Upstream ETW Loss: ", ", Lost before capture: "},
    {" Warning        : DEGRADED (Kernel ETW session inactive - DPC/ISR, Disk, CSwitch, Page Fault unavailable)\n",
     " Warning        : DEGRADED (system event probes inactive: interrupts, disk, context switches, page faults)\n"},
    {" Warning        : DEGRADED (Kernel ETW session inactive - DPC/ISR, Disk, Page Fault unavailable)\n",
     " Warning        : DEGRADED (system event probes inactive: interrupts, disk, page faults)\n"},
};

} // namespace

std::string_view platform_text(std::string_view text) noexcept {
    const auto* found = std::find_if(std::begin(TRANSLATIONS), std::end(TRANSLATIONS),
                                     [text](const Translation& item) { return item.windows == text; });
    return found != std::end(TRANSLATIONS) ? found->linux_text : text;
}

} // namespace stuttometer
