#include "linux/launcher/look.hpp"

namespace stuttometer::launcher {

namespace {

constexpr double QUIET_SHARE = 0.25;  // stays above 6:1 on the Breeze themes
constexpr double HAIRLINE_SHARE = 0.82;

// Contrast of the text on each: at least 6:1.
const BandColors STOP_LIGHT{QColor(0xA51D2D), QColor(0xFFFFFF)}, STOP_DARK{QColor(0xA32A3D), QColor(0xFFFFFF)};
const BandColors DOUBT_LIGHT{QColor(0xF5C84C), QColor(0x231F12)}, DOUBT_DARK{QColor(0x6B4E0A), QColor(0xFFF3D1)};
// The violet of the inks of chart recorders. 8:1 on the paper of both Breeze themes.
const QColor INK_LIGHT(0x5E3A94), INK_DARK(0xB9A0EE);

} // namespace

QColor mix(const QColor& a, const QColor& b, double share) {
    const auto channel = [share](int x, int y) { return static_cast<int>(x + (y - x) * share); };
    return {channel(a.red(), b.red()), channel(a.green(), b.green()), channel(a.blue(), b.blue())};
}

bool is_dark(const QPalette& palette) { return palette.color(QPalette::Window).lightness() < palette.color(QPalette::WindowText).lightness(); }

QColor quiet(const QPalette& palette, QPalette::ColorRole text, QPalette::ColorRole back) {
    return mix(palette.color(text), palette.color(back), QUIET_SHARE);
}

QColor hairline(const QPalette& palette, QPalette::ColorRole back) {
    return mix(palette.color(QPalette::WindowText), palette.color(back), HAIRLINE_SHARE);
}

BandColors band_colors(Sign sign, const QPalette& palette) {
    if (sign == Sign::STOP) return is_dark(palette) ? STOP_DARK : STOP_LIGHT;
    if (sign == Sign::DOUBT) return is_dark(palette) ? DOUBT_DARK : DOUBT_LIGHT;
    return {palette.color(QPalette::Window), palette.color(QPalette::WindowText)};
}

QColor chosen_back(const QPalette& palette) { return mix(palette.color(QPalette::Base), palette.color(QPalette::Highlight), 0.28); }

QColor trace_ink(const QPalette& palette) { return is_dark(palette) ? INK_DARK : INK_LIGHT; }

} // namespace stuttometer::launcher
