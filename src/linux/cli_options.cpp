#include "linux/cli_options.hpp"

#include <CLI/CLI.hpp>

#include "linux/display_refresh.hpp"

namespace stuttometer::linux_port {

namespace {

struct OptionText {
    const char* name;
    const char* text;
};

constexpr OptionText DESCRIPTIONS[] = {
    {"--present-threshold-ms", "Frame interval threshold in ms (default: one refresh of the display, 16.67 ms at 60 Hz)"},
    {"--dpc-threshold-us", "Soft interrupt threshold in microseconds (default: 1000)"},
    {"--isr-threshold-us", "Interrupt handler threshold in microseconds (default: 500)"},
    {"--d3d12-pso-threshold-ms", "Vulkan pipeline creation threshold in ms; covers DXVK and VKD3D-Proton (default: 5)"},
    {"--mem-alloc-threshold-mb", "Threshold in MB for memory touched for the first time in one burst (default: 16)"},
    {"--mem-trim-threshold-mb", "Threshold in MB for game memory moved to swap (default: 4)"},
    {"--mem-physical-latency-us", "Memory reclaim and compaction threshold in us (default: 1000)"},
    {"--transition-salience", "Do not report loading screens and state transitions (default: disabled)"},
    {"--dump-events", "Stream events to an NDJSON file (or - for stdout)"},
    {"--redact-addresses", "Zero out event source tokens in JSON reports (they are never kernel addresses)"},
    {"--self-check", "Check privileges, kernel probes, GPU drivers and display, then exit"},
};

// Options whose event source or user interface does not exist here.
constexpr OptionText WITHOUT_EFFECT[] = {
    {"--vram-threshold-mb", "GPU memory eviction is not observed on Linux"},
    {"--osd-min-severity", "there is no on-screen display on Linux"},
};

// CLI::Range lets NaN through.
void set_refresh_rate(double hz) {
    if (!(hz >= 20.0 && hz <= 1000.0)) throw CLI::ValidationError("--refresh-hz", "must be between 20 and 1000");
    linux_impl::force_refresh_rate(hz);
}

} // namespace

void adapt_options(CLI::App& app) {
    app.description("Stuttometer for Linux - finds out why a game stutters, using eBPF");
    for (const OptionText& item : DESCRIPTIONS) app.get_option(item.name)->description(item.text);
    for (const OptionText& item : WITHOUT_EFFECT) {
        app.get_option(item.name)->description(std::string("No effect: ") + item.text);
    }
    // Handled and removed before this parser runs: listed here for --help.
    app.add_option("--run-as", "User to continue as after loading the kernel programs (default: who called sudo)")
        ->type_name("USER")
        ->group("General");
    app.add_option_function<double>("--refresh-hz", set_refresh_rate,
                                    "Refresh rate, 20 to 1000, of the display the game is on (default: the fastest "
                                    "active display)")
        ->group("Detection");
}

void warn_about_options(const CLI::App& app, std::ostream& err) {
    for (const OptionText& item : WITHOUT_EFFECT) {
        if (app.count(item.name) > 0) {
            err << "warn: [STUTTOMETER] " << item.name << " has no effect: " << item.text << ".\n";
        }
    }
}

} // namespace stuttometer::linux_port
