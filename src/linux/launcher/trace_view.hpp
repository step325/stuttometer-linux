#pragma once

#include <QWidget>

#include "linux/launcher/trace_model.hpp"

namespace stuttometer::launcher {

// The paper of a chart recorder: one pen for each cause. A smooth game draws a flat line, a stutter a spike as
// high as the frame was late. The table below it says the same in words and is the way for the keyboard.
class TraceView : public QWidget {
    Q_OBJECT

public:
    explicit TraceView(QWidget* parent = nullptr);

    void begin();
    int add(const ReportEntry& entry);  // the number of the stutter
    void advance();                     // to the present time
    void mark(int number);              // 0 for none
    const TraceModel& model() const noexcept { return model_; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void spike_chosen(int number);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    bool event(QEvent* event) override;

private:
    static constexpr int BELOW_PEN = 9;  // from the flat line to the end of its lane

    struct Columns {  // from left to right
        int name, count_end, trace, trace_end, longest_end;
    };

    void refresh();
    Columns columns() const;
    int header_height() const;
    int lane_height() const;
    double x_of(qint64 at_ms, const Columns& columns) const;
    double base_of(size_t lane) const;
    const Spike* spike_near(const QPoint& place) const;
    void paint_axis(QPainter& painter, const Columns& columns) const;
    void paint_words(QPainter& painter, const Columns& columns, size_t lane) const;
    void paint_pen(QPainter& painter, const Columns& columns, size_t lane) const;
    void paint_mark(QPainter& painter, const Columns& columns, size_t lane) const;

    TraceModel model_;
    std::vector<Lane> lanes_;  // as they are shown; one without a name before the first stutter
    int marked_{0};
};

} // namespace stuttometer::launcher
