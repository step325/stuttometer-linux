#include "linux/launcher/stutter_panel.hpp"

#include <QVBoxLayout>

#include "linux/launcher/look.hpp"
#include "linux/launcher/strings.hpp"
#include "linux/launcher/widgets.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int CELL_PADDING = 6;  // of the table: its text stands below that of the trace

const char* text_without_stutters(bool is_running, FrameSight sight) {
    if (is_running) return sight == FrameSight::DOUBT ? text::NO_FRAMES : text::NO_STUTTERS;
    if (sight == FrameSight::WATCHING) return text::NO_STUTTERS_AT_END;
    return sight == FrameSight::DOUBT ? text::NO_FRAMES_AT_END : text::NO_GAME_AT_END;
}

} // namespace

StutterPanel::StutterPanel(QWidget* parent)
    : QWidget(parent), answer_(make_label({}, TextRole::TITLE, "report_summary")), trace_(new TraceView), table_(new ReportTable),
      table_block_(new QWidget) {
    clock_.setInterval(1000);
    connect(&clock_, &QTimer::timeout, trace_, &TraceView::advance);
    connect(trace_, &TraceView::spike_chosen, table_, &ReportTable::choose);
    connect(table_, &ReportTable::stutter_chosen, trace_, &TraceView::mark);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    answer_->setContentsMargins(measure::MARGIN, 0, measure::MARGIN, 0);
    layout->addWidget(answer_);
    layout->addSpacing(measure::NEAR);
    layout->addWidget(trace_, 3);
    table_block_->setBackgroundRole(QPalette::Base);
    table_block_->setAutoFillBackground(true);
    auto* inset = new QHBoxLayout(table_block_);
    inset->setContentsMargins(measure::MARGIN - CELL_PADDING, 0, measure::MARGIN - CELL_PADDING, 0);
    inset->addWidget(table_);
    layout->addWidget(table_block_, 2);
    layout->addStretch();
    begin();
}

void StutterPanel::begin() {
    table_->setRowCount(0);
    trace_->begin();
    sight_ = FrameSight::WAITING;
    show_answer();
}

void StutterPanel::add(const ReportEntry& entry) {
    table_->add(trace_->add(entry), entry);
    show_answer();
}

void StutterPanel::set_running(bool is_running) {
    is_running ? clock_.start() : clock_.stop();
    show_answer();
}

void StutterPanel::set_sight(FrameSight sight) {
    if (sight_ == sight) return;
    sight_ = sight;
    show_answer();
}

void StutterPanel::show_answer() {
    const std::vector<Lane> lanes = trace_->model().lanes(0);
    table_block_->setVisible(!lanes.empty());
    if (lanes.empty()) {
        answer_->setText(say(text_without_stutters(clock_.isActive(), sight_)));
        return;
    }
    answer_->setText(say(text::LEADING_CAUSE).arg(lanes.front().cause, QString::number(lanes.front().count), QString::number(total())));
}

} // namespace stuttometer::launcher
