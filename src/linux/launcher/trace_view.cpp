#include "linux/launcher/trace_view.hpp"

#include <algorithm>
#include <cmath>

#include <QDateTime>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QToolTip>

#include "linux/launcher/look.hpp"
#include "linux/launcher/report_table.hpp"
#include "linux/launcher/strings.hpp"

namespace stuttometer::launcher {

namespace {

constexpr size_t MAX_LANES = 7;
constexpr int LANE_MIN = 32, LANE_USUAL = 48, LANE_MAX = 72;
constexpr int FOOT = 10;         // below the last lane
constexpr int EDGE = 4;          // so that a spike at the end is whole
constexpr int NEAR_SPIKE = 12;   // for the mouse

} // namespace

TraceView::TraceView(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("trace"));
    setAccessibleName(say(text::TRACE_NAME));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setMouseTracking(true);
    begin();
}

void TraceView::begin() {
    model_.begin(QDateTime::currentMSecsSinceEpoch());
    marked_ = 0;
    refresh();
}

int TraceView::add(const ReportEntry& entry) {
    const int number = model_.add(entry);
    refresh();
    return number;
}

void TraceView::advance() {
    model_.advance(QDateTime::currentMSecsSinceEpoch());
    update();
}

void TraceView::mark(int number) {
    marked_ = number;
    update();
}

void TraceView::refresh() {
    const size_t before = lanes_.size();
    lanes_ = model_.lanes(MAX_LANES);
    QStringList words;
    for (const Lane& lane : lanes_) words += lane.cause + " " + QString::number(lane.count);
    setAccessibleDescription(words.join(", "));
    if (lanes_.empty()) lanes_.push_back({});
    if (lanes_.size() != before) {
        setMaximumHeight(header_height() + FOOT + static_cast<int>(lanes_.size()) * LANE_MAX);
        updateGeometry();
    }
    update();
}

int TraceView::header_height() const { return fontMetrics().height() + 2 * measure::NEAR; }
int TraceView::lane_height() const { return (height() - header_height() - FOOT) / static_cast<int>(lanes_.size()); }
QSize TraceView::sizeHint() const { return {600, header_height() + FOOT + static_cast<int>(lanes_.size()) * LANE_USUAL}; }
QSize TraceView::minimumSizeHint() const { return {400, header_height() + FOOT + static_cast<int>(lanes_.size()) * LANE_MIN}; }

TraceView::Columns TraceView::columns() const {
    if (model_.total() == 0) return {measure::MARGIN, 0, measure::MARGIN, width() - measure::MARGIN, 0};
    const QFontMetrics metrics = fontMetrics();
    int names = metrics.horizontalAdvance(say(text::COLUMN_CAUSE));
    for (const Lane& lane : lanes_) names = std::max(names, metrics.horizontalAdvance(lane.cause));
    names = std::min(names, width() / 3);
    Columns result{};
    result.name = measure::MARGIN;
    result.count_end = result.name + names + measure::GAP + metrics.horizontalAdvance(say(text::COLUMN_COUNT));
    result.trace = result.count_end + measure::GAP;
    result.longest_end = width() - measure::MARGIN;
    result.trace_end = result.longest_end - metrics.horizontalAdvance(QStringLiteral("00,000.0 ms")) - measure::NEAR;
    return result;
}

double TraceView::x_of(qint64 at_ms, const Columns& columns) const {
    return columns.trace + EDGE + model_.position(at_ms) * (columns.trace_end - columns.trace - 2 * EDGE);
}

double TraceView::base_of(size_t lane) const {
    return header_height() + static_cast<int>(lane + 1) * lane_height() - BELOW_PEN + 0.5;
}

const Spike* TraceView::spike_near(const QPoint& place) const {
    const int lane = place.y() < header_height() ? -1 : (place.y() - header_height()) / std::max(1, lane_height());
    if (lane < 0 || static_cast<size_t>(lane) >= lanes_.size()) return nullptr;
    const Columns where = columns();
    const Spike* nearest = nullptr;
    double distance = NEAR_SPIKE;
    for (const Spike& spike : lanes_[static_cast<size_t>(lane)].spikes) {
        const double away = std::abs(x_of(spike.at_ms, where) - place.x());
        if (away < distance) {
            nearest = &spike;
            distance = away;
        }
    }
    return nearest;
}

void TraceView::mousePressEvent(QMouseEvent* event) {
    if (const Spike* spike = spike_near(event->position().toPoint())) emit spike_chosen(spike->number);
}

bool TraceView::event(QEvent* event) {
    if (event->type() != QEvent::ToolTip) return QWidget::event(event);
    const auto* help = static_cast<QHelpEvent*>(event);
    const Spike* spike = spike_near(help->pos());
    const QString tip = spike == nullptr ? QString() : say(text::SPIKE_TIP).arg(time_text(spike->at_ms), duration_text(spike->duration_ms));
    QToolTip::showText(help->globalPos(), tip, this);
    return true;
}

} // namespace stuttometer::launcher
