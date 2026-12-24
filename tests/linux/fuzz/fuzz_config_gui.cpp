// JSON settings to GuiConfig (src/gui_config.cpp): malformed JSON, wrong types, numbers out of
// range. Whatever the file says, the result must stay within the documented limits.
#include "fuzz_common.hpp"
#include "stuttometer/gui_config.hpp"

using namespace stuttometer;

namespace {

bool is_within(double value, double low, double high) { return value >= low && value <= high; }  // false for NaN

struct Settings {
    GuiConfig config;
    uint32_t hotkey{0};
    uint32_t modifiers{0};
    bool sounds{false};
    bool advanced{false};
    std::string last_target;
    std::string browsed_target;

    void load(const nlohmann::json& json) {
        deserialize_gui_settings_from_json(json, config, hotkey, modifiers, sounds, advanced, last_target, browsed_target);
    }
};

void check_limits(const GuiConfig& config) {
    FUZZ_CHECK(is_within(config.window_pre_ms, 50, 1000) && is_within(config.window_post_ms, 0, 200));
    FUZZ_CHECK(is_within(config.cooldown_ms, 100, 10000) && is_within(config.present_threshold_ms, 2, 200));
    FUZZ_CHECK(is_within(config.smi_severity_threshold_ms, 10, 100));
    FUZZ_CHECK(is_within(config.buffer_slots, MIN_BUFFER_SLOTS, MAX_BUFFER_SLOTS));
    FUZZ_CHECK(is_within(config.spike_multiplier, 1.2, 10) && is_within(config.min_spike_delta_ms, 1, 50));
    FUZZ_CHECK(is_within(config.judder_swing_ratio, 0.1, 1) && is_within(config.judder_min_alternations, 1, 50));
    FUZZ_CHECK(is_within(config.dwm_min_missed_vblanks, 1, 50));
    FUZZ_CHECK(is_within(config.kernel_frame_stall_min_missed_vblanks, 1, 50));
    FUZZ_CHECK(is_within(config.ui_scale, 1, 1.5) && is_within(config.osd_duration_ms, 500, 10000));
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    const auto json = nlohmann::json::parse(data, data + size, nullptr, false);
    if (json.is_discarded()) return 0;
    Settings settings;
    settings.load(json);
    check_limits(settings.config);

    // Saving what was loaded and loading it again must work and stay within the limits.
    Settings again;
    again.load(serialize_gui_settings_to_json(settings.config, settings.hotkey, settings.modifiers, settings.sounds,
                                              settings.advanced, settings.last_target, settings.browsed_target));
    check_limits(again.config);
    return 0;
}
