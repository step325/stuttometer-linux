#include "linux/launcher/trace_paint.hpp"

#include <algorithm>
#include <cmath>

namespace stuttometer::launcher {

namespace {

constexpr double STEP = 0.5;        // pixels between two points
constexpr double HALF_WIDTH = 2.5;  // of a spike at its foot
constexpr double LEAST_HEIGHT = 4;  // whatever is counted is seen

} // namespace

void draw_pen(QPainter& painter, const PenLine& line, const std::vector<Peak>& peaks, const QColor& ink, const QColor& paper) {
    std::vector<double> heights(static_cast<size_t>(std::max(0, line.right - line.left) / STEP) + 1, 0.0);
    const auto index = [&](double x) { return std::clamp((x - line.left) / STEP, 0.0, static_cast<double>(heights.size() - 1)); };
    for (const Peak& peak : peaks) {
        const double height = std::max(LEAST_HEIGHT, peak.height), center = std::round(index(peak.x));
        const double reach = HALF_WIDTH / STEP;
        for (double i = std::max(0.0, center - reach); i <= std::min(center + reach, static_cast<double>(heights.size() - 1)); ++i) {
            double& point = heights[static_cast<size_t>(i)];
            point = std::max(point, height * (1 - std::abs(i - center) / reach));
        }
    }
    QPolygonF shape;
    shape.reserve(static_cast<qsizetype>(heights.size()) + 2);
    for (size_t i = 0; i < heights.size(); ++i) shape << QPointF(line.left + static_cast<double>(i) * STEP, line.y - heights[i]);
    painter.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawPolyline(shape);
    shape << QPointF(line.right, line.y) << QPointF(line.left, line.y);
    painter.setPen(Qt::NoPen);
    painter.setBrush(ink);
    painter.drawPolygon(shape);
    painter.setPen(QPen(paper, 2.5));
    for (const Peak& peak : peaks) {
        const double y = line.y - peak.height * 0.6;
        if (peak.is_cut) painter.drawLine(QPointF(peak.x - 4, y + 2), QPointF(peak.x + 4, y - 2));
    }
}

} // namespace stuttometer::launcher
