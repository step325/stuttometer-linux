#pragma once

// Colors and measures. Everything takes the colors of the desktop theme; the launcher adds only those of the
// two signs about anti-cheats and the ink of the trace.

#include <QColor>
#include <QPalette>

namespace stuttometer::launcher {

// What a page has to say before anything else. Each one has its own shape, readable without color.
enum class Sign {
    PLAIN,    // no sign
    WAITING,  // three dots
    OPEN,     // an empty ring: nothing was recognized. Not a check mark, which would promise too much
    DOUBT,    // a triangle with a question mark
    STOP,     // no entry
};

struct BandColors {
    QColor back;
    QColor text;
};

namespace measure {

constexpr int MARGIN = 24;       // from the edges of a page
constexpr int GAP = 24;          // between groups
constexpr int NEAR = 8;          // inside a group
constexpr int CONTROL = 36;      // height of buttons and fields
constexpr int SIDE_COLUMN = 128;  // signs and field names; what they belong to begins after it

} // namespace measure

// share: 0 is all of a, 1 all of b.
QColor mix(const QColor& a, const QColor& b, double share);
bool is_dark(const QPalette& palette);
QColor quiet(const QPalette& palette, QPalette::ColorRole text, QPalette::ColorRole back);
QColor hairline(const QPalette& palette, QPalette::ColorRole back);
BandColors band_colors(Sign sign, const QPalette& palette);
// A tint behind the chosen line, and not the full color of the theme, on which white text is hard to read.
QColor chosen_back(const QPalette& palette);
QColor trace_ink(const QPalette& palette);

} // namespace stuttometer::launcher
