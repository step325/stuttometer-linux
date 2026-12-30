#include "linux/launcher/capture_page.hpp"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include "linux/launcher/look.hpp"
#include "linux/launcher/widgets.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int MAX_OUTPUT_LINES = 2000;

// Red and yellow belong to the anti-cheat. Everything else is said in words.
Sign sign_of(CaptureEnd end) {
    if (end == CaptureEnd::ANTI_CHEAT) return Sign::STOP;
    return end == CaptureEnd::UNDETERMINED ? Sign::DOUBT : Sign::PLAIN;
}

} // namespace

CapturePage::CapturePage(QWidget* parent)
    : QWidget(parent), band_(new SignBand("capture")), stop_(make_button(say(text::STOP_CAPTURE), "stop_capture")),
      force_(make_button(say(text::FORCE_STOP), "force_stop")), back_(make_button(say(text::BACK_TO_GAMES), "new_capture")),
      line_(new QLineEdit), line_block_(make_copy_row(line_, say(text::COPY_COMMAND), "copy_command")), stutters_(new StutterPanel),
      shows_messages_(new QCheckBox(say(text::SHOW_MESSAGES))), output_(new QPlainTextEdit) {
    line_->setObjectName(QStringLiteral("terminal_line"));
    line_block_->layout()->setContentsMargins(measure::MARGIN, 0, measure::MARGIN, 0);
    output_->setObjectName(QStringLiteral("output"));
    output_->setReadOnly(true);
    output_->setTabChangesFocus(true);
    output_->setMaximumBlockCount(MAX_OUTPUT_LINES);
    output_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    output_->setFrameShape(QFrame::NoFrame);
    output_->setMinimumHeight(96);
    output_->document()->setDocumentMargin(measure::MARGIN);
    connect(stop_, &QPushButton::clicked, this, &CapturePage::stop_requested);
    connect(force_, &QPushButton::clicked, this, &CapturePage::force_requested);
    connect(back_, &QPushButton::clicked, this, &CapturePage::closed);
    for (QPushButton* button : {force_, stop_, back_}) band_->add_button(button);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(measure::GAP - measure::NEAR);
    layout->addWidget(band_);
    layout->addWidget(line_block_);
    layout->addWidget(stutters_, 3);
    layout->addWidget(output_, 1);
    layout->addWidget(make_foot());
}

QWidget* CapturePage::make_foot() {
    shows_messages_->setObjectName(QStringLiteral("show_messages"));
    connect(shows_messages_, &QCheckBox::toggled, output_, &QWidget::setVisible);
    output_->hide();
    auto* open = make_button(say(text::OPEN_FOLDER), "open_folder");
    connect(open, &QPushButton::clicked, this, &CapturePage::folder_requested);
    auto* foot = new QWidget;
    auto* row = new QHBoxLayout(foot);
    row->setContentsMargins(measure::MARGIN, 0, measure::MARGIN, measure::GAP - measure::NEAR);
    row->addWidget(shows_messages_);
    row->addStretch();
    row->addWidget(open);
    return foot;
}

void CapturePage::begin(const QString& description, bool is_process) {
    description_ = description;
    is_process_ = is_process;
    messages_.clear();
    line_->clear();
    stutters_->begin();
    output_->clear();
    shows_messages_->setChecked(false);
    show_state(CaptureState::STARTING);
}

void CapturePage::show_state(CaptureState state) {
    if (state == CaptureState::ENDED) return;  // show_end() knows how
    const CaptureText text = text_of(state);
    const char* const detail = is_process_ && state == CaptureState::RUNNING ? text::STATE_RUNNING_PROCESS_DETAIL : text.detail;
    band_->show_sign(Sign::PLAIN, say(text.title), description_ + ". " + say(detail));
    stutters_->setVisible(state != CaptureState::STARTING);
    stutters_->set_running(state == CaptureState::RUNNING);
    line_block_->hide();
    force_->hide();
    back_->hide();
    stop_->show();
    stop_->setEnabled(state != CaptureState::STOPPING);
}

void CapturePage::show_slow_stop() {
    band_->set_detail(say(text::STATE_STOP_SLOW));
    force_->show();
}

void CapturePage::show_end(CaptureEnd end, const QString& terminal_line) {
    const CaptureText text = text_of(end);
    const bool must_not_start = can_use_terminal(end) && terminal_line.isEmpty();
    band_->show_sign(sign_of(end), say(text.title), say(must_not_start ? text::REFUSED_PROGRAM : text.detail), description_);
    line_->setText(terminal_line);
    line_->setCursorPosition(0);
    line_block_->setVisible(!terminal_line.isEmpty());
    stutters_->set_running(false);
    stutters_->setVisible(stutters_->total() > 0 || end == CaptureEnd::NORMAL);
    const bool saw_the_game = messages_.sight() == FrameSight::WATCHING || stutters_->total() > 0;
    if (end != CaptureEnd::NORMAL || !saw_the_game) shows_messages_->setChecked(true);
    force_->hide();
    stop_->hide();
    back_->show();
    back_->setFocus();
}

void CapturePage::add_output(const QString& text) {
    QTextCursor end(output_->document());
    end.movePosition(QTextCursor::End);
    end.insertText(text);
    output_->ensureCursorVisible();

    const FrameSight before = messages_.sight();
    const bool had_ended = messages_.has_target_ended();
    messages_.add(text);
    stutters_->set_sight(messages_.sight());
    if (messages_.sight() == FrameSight::DOUBT && before != FrameSight::DOUBT) shows_messages_->setChecked(true);
    if (messages_.has_target_ended() && !had_ended) band_->set_detail(say(text::STATE_TARGET_ENDED));
}

} // namespace stuttometer::launcher
