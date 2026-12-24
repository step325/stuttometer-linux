#include "linux/launcher/trace_view.hpp"

#include <algorithm>
#include <cmath>

#include <QDateTime>
#include <QLocale>
#include <QPainter>

#include "linux/launcher/look.hpp"
#include "linux/launcher/report_table.hpp"
#include "linux/launcher/strings.hpp"
#include "linux/launcher/trace_paint.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int ABOVE_SPIKE = 4;
constexpr int TICK_SPACE = 110;  // one time for each of these

} // namespace

void TraceView::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), palette().color(QPalette::Base));
    const Columns place = columns();
    paint_axis(painter, place);
    for (size_t lane = 0; lane < lanes_.size(); ++lane) {
        if (lanes_[lane].count > 0) paint_words(painter, place, lane);
        paint_pen(painter, place, lane);
        paint_mark(painter, place, lane);
    }
}

void TraceView::paint_axis(QPainter& painter, const Columns& columns) const {
    const QColor line = hairline(palette(), QPalette::Base), words = quiet(palette(), QPalette::Text, QPalette::Base);
    const int header = header_height();
    painter.fillRect(QRect(0, 0, width(), 1), line);
    painter.fillRect(QRect(0, height() - 1, width(), 1), line);
    const auto write = [&](int left, int right, Qt::Alignment side, const QString& what) {
        painter.setPen(words);
        painter.drawText(QRect(left, 0, right - left, header), side | Qt::AlignVCenter, what);
    };
    if (lanes_.front().count > 0) {
        write(columns.name, columns.count_end, Qt::AlignLeft, say(text::COLUMN_CAUSE));
        write(columns.name, columns.count_end, Qt::AlignRight, say(text::COLUMN_COUNT));
        write(columns.trace_end, columns.longest_end, Qt::AlignRight, say(text::COLUMN_LONGEST));
    }
    const int offset_s = QDateTime::fromMSecsSinceEpoch(model_.start_ms()).offsetFromUtc();
    const std::vector<qint64> ticks = model_.ticks((columns.trace_end - columns.trace) / TICK_SPACE, offset_s);
    const bool has_seconds = ticks.size() > 1 && ticks[1] - ticks[0] < 60'000;
    for (const qint64 tick : ticks) {
        const int x = static_cast<int>(std::lround(x_of(tick, columns)));
        painter.fillRect(QRect(x, header, 1, height() - header), line);
        write(x - TICK_SPACE / 2, x + TICK_SPACE / 2, Qt::AlignHCenter,
              QDateTime::fromMSecsSinceEpoch(tick).toString(has_seconds ? "HH:mm:ss" : "HH:mm"));
    }
}

void TraceView::paint_words(QPainter& painter, const Columns& columns, size_t lane) const {
    const QFontMetrics metrics = fontMetrics();
    const double text_base = base_of(lane) + 1;  // the words stand on the line of the pen
    painter.setPen(palette().color(QPalette::Text));
    const auto write_to = [&](int right, const QString& what) {
        painter.drawText(QPointF(right - metrics.horizontalAdvance(what), text_base), what);
    };
    const int room = columns.count_end - metrics.horizontalAdvance(say(text::COLUMN_COUNT)) - measure::GAP - columns.name;
    painter.drawText(QPointF(columns.name, text_base), metrics.elidedText(lanes_[lane].cause, Qt::ElideRight, room));
    write_to(columns.count_end, QLocale::c().toString(lanes_[lane].count));
    write_to(columns.longest_end, duration_text(lanes_[lane].longest_ms));
}

void TraceView::paint_pen(QPainter& painter, const Columns& columns, size_t lane) const {
    std::vector<Peak> peaks;
    const double room = lane_height() - BELOW_PEN - ABOVE_SPIKE;
    for (const Spike& spike : lanes_[lane].spikes) {
        peaks.push_back({x_of(spike.at_ms, columns), room * model_.height(spike.duration_ms), spike.duration_ms > model_.top_ms()});
    }
    draw_pen(painter, {columns.trace, columns.trace_end, base_of(lane)}, peaks, trace_ink(palette()), palette().color(QPalette::Base));
}

void TraceView::paint_mark(QPainter& painter, const Columns& columns, size_t lane) const {
    if (marked_ == 0) return;
    for (const Spike& spike : lanes_[lane].spikes) {
        if (spike.number != marked_) continue;
        const double x = x_of(spike.at_ms, columns), base = base_of(lane);
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().color(QPalette::Text));
        painter.drawPolygon(QPolygonF{{x, base + 2}, {x - 6, base + 8.5}, {x + 6, base + 8.5}});
    }
}

} // namespace stuttometer::launcher
