#pragma once

#include <QLabel>
#include <QTimer>
#include <QWidget>

#include "linux/launcher/capture_messages.hpp"
#include "linux/launcher/report_table.hpp"
#include "linux/launcher/trace_view.hpp"

namespace stuttometer::launcher {

// Why the game stutters: the answer in one line, the trace and every stutter. The line chosen in the table is
// marked in the trace, and the other way round.
class StutterPanel : public QWidget {
    Q_OBJECT

public:
    explicit StutterPanel(QWidget* parent = nullptr);

    void begin();
    void add(const ReportEntry& entry);
    void set_running(bool is_running);  // the paper moves only then
    void set_sight(FrameSight sight);   // "no stutters" is said only of a game that was seen
    int total() const noexcept { return trace_->model().total(); }

private:
    void show_answer();

    QLabel* answer_;
    TraceView* trace_;
    ReportTable* table_;
    QWidget* table_block_;
    QTimer clock_;
    FrameSight sight_{FrameSight::WAITING};
};

} // namespace stuttometer::launcher
