#pragma once

// One line of the trace, drawn by a pen that never leaves the paper.

#include <vector>

#include <QColor>
#include <QPainter>

namespace stuttometer::launcher {

struct Peak {
    double x;
    double height;
    bool is_cut;  // longer than the scale: drawn with a gap
};

struct PenLine {
    int left, right;
    double y;
};

void draw_pen(QPainter& painter, const PenLine& line, const std::vector<Peak>& peaks, const QColor& ink, const QColor& paper);

} // namespace stuttometer::launcher
