#include "linux/cli_options.hpp"

#include <CLI/CLI.hpp>

#include "linux/display_refresh.hpp"
#include "stuttometer/linux/frame_source.hpp"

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

void set_frame_source(const std::string& name) {
    if (name == "probe") return select_frame_source(FrameSource::PROBE);
    if (name == "kernel") return select_frame_source(FrameSource::KERNEL);
    if (name == "mangohud") return select_frame_source(FrameSource::MANGOHUD_LOG);
    throw CLI::ValidationError("--frame-source", "must be probe, kernel or mangohud");
}

// Handled before this parser runs, when they come first. Here they are listed for --help.
void list_check_commands(CLI::App& app) {
    constexpr OptionText COMMANDS[] = {
        {"--check-game", "Say as JSON whether the game in this folder has a known anti-cheat, then exit (4: it has, 5: unclear)"},
        {"--check-pid", "The same for a running game"},
    };
    const auto misplaced = [](const std::string&) { return std::string("must be the first and only option"); };
    app.add_option(COMMANDS[0].name, COMMANDS[0].text)->type_name("DIR")->check(misplaced)->group("Anti-cheat");
    app.add_option(COMMANDS[1].name, COMMANDS[1].text)->type_name("PID")->check(misplaced)->group("Anti-cheat");
    app.add_flag_callback("--disclaimer", [] { throw CLI::ValidationError("--disclaimer", "must be the only option"); },
                          "Print the disclaimer, then exit")->group("Anti-cheat");
    app.add_option_function<std::string>("--frame-source", set_frame_source,
                                         "Where frame times come from. probe: a probe in the graphics driver, refused for games "
                                         "with a known anti-cheat. kernel: requests to the graphics driver, without touching the "
                                         "game, NVIDIA only. mangohud: the log of MangoHud, a library in the game. Only probe "
                                         "sees shader compilation (default: probe)")
        ->type_name("probe|kernel|mangohud")
        ->group("Anti-cheat");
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
    list_check_commands(app);
}

void warn_about_options(const CLI::App& app, std::ostream& err) {
    for (const OptionText& item : WITHOUT_EFFECT) {
        if (app.count(item.name) > 0) {
            err << "warn: [STUTTOMETER] " << item.name << " has no effect: " << item.text << ".\n";
        }
    }
}

} // namespace stuttometer::linux_port
