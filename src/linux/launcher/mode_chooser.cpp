#include "linux/launcher/mode_chooser.hpp"

#include <QLineEdit>
#include <QVBoxLayout>

#include "linux/launcher/look.hpp"
#include "linux/launcher/strings.hpp"
#include "linux/launcher/widgets.hpp"

namespace stuttometer::launcher {

// "~" is expanded by MangoHud itself.
QString mangohud_launch_options() {
    return QStringLiteral("MANGOHUD_CONFIG=autostart_log=1,output_folder=~/stuttometer-logs mangohud %command%");
}

QString mangohud_log_folder(const QString& home) { return home + "/stuttometer-logs"; }

ModeChooser::ModeChooser(bool has_nvidia_driver, QWidget* parent)
    : QWidget(parent), probe_(new QRadioButton(say(text::MODE_PROBE))), kernel_(new QRadioButton(say(text::MODE_KERNEL))),
      mangohud_(new QRadioButton(say(text::MODE_MANGOHUD))),
      probe_detail_(make_label({}, TextRole::HINT, "mode_probe_detail")), steps_(make_steps()) {
    probe_->setObjectName(QStringLiteral("mode_probe"));
    kernel_->setObjectName(QStringLiteral("mode_kernel"));
    kernel_->setEnabled(has_nvidia_driver);
    mangohud_->setObjectName(QStringLiteral("mode_mangohud"));
    auto* right = new QWidget;  // as wide as the page: a bare layout would be as wide as its radio buttons
    auto* choices = new QVBoxLayout(right);
    choices->setContentsMargins(0, 0, 0, 0);
    choices->setSpacing(2);
    choices->addWidget(probe_);
    choices->addLayout(under_the_text_of(probe_, probe_detail_));
    choices->addSpacing(measure::NEAR);
    choices->addWidget(kernel_);
    const char* const kernel_detail = has_nvidia_driver ? text::MODE_KERNEL_DETAIL : text::MODE_KERNEL_MISSING;
    choices->addLayout(under_the_text_of(kernel_, make_label(say(kernel_detail), TextRole::HINT)));
    choices->addSpacing(measure::NEAR);
    choices->addWidget(mangohud_);
    choices->addLayout(under_the_text_of(mangohud_, make_label(say(text::MODE_MANGOHUD_DETAIL), TextRole::HINT)));
    choices->addLayout(under_the_text_of(mangohud_, steps_));
    auto* grid = make_side_grid();
    grid->addWidget(make_side_name(text::MODE_TITLE), 0, 0, Qt::AlignTop);
    grid->addWidget(right, 0, 1);
    setLayout(grid);
    connect(mangohud_, &QRadioButton::toggled, steps_, &QWidget::setVisible);
    for (const FrameMode mode : {FrameMode::PROBE, FrameMode::KERNEL, FrameMode::MANGOHUD}) {
        connect(button_of(mode), &QRadioButton::clicked, this, [this, mode] { emit chosen_by_user(mode); });
    }
    set_verdict({});
}

QWidget* ModeChooser::make_steps() {
    auto* line = new QLineEdit(mangohud_launch_options());
    line->setObjectName(QStringLiteral("launch_options"));
    auto* steps = new QWidget;
    steps->setObjectName(QStringLiteral("mangohud_steps"));
    auto* layout = new QVBoxLayout(steps);
    layout->setContentsMargins(0, measure::NEAR, 0, 0);
    layout->setSpacing(measure::NEAR);
    layout->addWidget(make_label(say(text::MANGOHUD_STEP_1)));
    layout->addWidget(make_copy_row(line, say(text::COPY_LINE), "copy_launch_options"));
    layout->addWidget(make_label(say(text::MANGOHUD_STEP_2)));
    layout->addWidget(make_label(say(text::MANGOHUD_NOTE), TextRole::HINT));
    return steps;
}

void ModeChooser::set_verdict(const GameVerdict& verdict) {
    const bool is_waiting = verdict.state() == VerdictState::PENDING;
    probe_detail_->setText(say(verdict.allows_probe() ? text::MODE_PROBE_DETAIL
                               : is_waiting           ? text::MODE_PROBE_WAITING
                                                      : text::MODE_PROBE_BLOCKED));
    probe_->setEnabled(verdict.allows_probe());
    (verdict.allows_probe() ? probe_ : mangohud_)->setChecked(true);
    steps_->setVisible(mangohud_->isChecked() && !is_waiting);
}

void ModeChooser::choose(FrameMode mode) {
    if (button_of(mode)->isEnabled()) button_of(mode)->setChecked(true);
}

QRadioButton* ModeChooser::button_of(FrameMode mode) const {
    switch (mode) {
        case FrameMode::PROBE: return probe_;
        case FrameMode::KERNEL: return kernel_;
        case FrameMode::MANGOHUD: break;
    }
    return mangohud_;
}

FrameMode ModeChooser::mode() const {
    if (probe_->isChecked()) return FrameMode::PROBE;
    return kernel_->isChecked() ? FrameMode::KERNEL : FrameMode::MANGOHUD;
}

} // namespace stuttometer::launcher
