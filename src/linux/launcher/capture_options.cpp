#include "linux/launcher/capture_options.hpp"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include "linux/launcher/look.hpp"
#include "linux/launcher/strings.hpp"
#include "linux/launcher/widgets.hpp"

namespace stuttometer::launcher {

namespace {

constexpr double AUTOMATIC_REFRESH = 19;  // one below the lowest rate the program accepts
constexpr int NUMBER_WIDTH = 140;

QLabel* field_name(const char* text) {
    QLabel* label = make_side_name(text);
    label->setMinimumHeight(measure::CONTROL);  // beside the first line of the field
    label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    return label;
}

} // namespace

CaptureOptions::CaptureOptions(const QString& report_folder, QWidget* parent)
    : QWidget(parent), name_block_(new QWidget), name_(new QComboBox), refresh_(new QDoubleSpinBox), folder_(new QLineEdit(report_folder)),
      redact_(new QCheckBox(say(text::REDACT))) {
    name_->setObjectName(QStringLiteral("process_name"));
    name_->setEditable(true);
    name_->setInsertPolicy(QComboBox::NoInsert);
    refresh_->setObjectName(QStringLiteral("refresh_rate"));
    refresh_->setRange(AUTOMATIC_REFRESH, 1000);
    refresh_->setDecimals(2);
    refresh_->setSuffix(QStringLiteral(" Hz"));
    refresh_->setSpecialValueText(say(text::REFRESH_AUTOMATIC));
    folder_->setObjectName(QStringLiteral("report_folder"));
    folder_->setReadOnly(true);
    redact_->setObjectName(QStringLiteral("redact"));
    for (QWidget* widget : std::initializer_list<QWidget*>{name_, refresh_, folder_}) widget->setMinimumHeight(measure::CONTROL);
    auto* change = make_button(say(text::CHANGE_FOLDER), "change_folder");
    connect(change, &QPushButton::clicked, this, &CaptureOptions::choose_folder);

    auto* names = make_side_grid();
    names->addWidget(field_name(text::PROCESS_NAME), 0, 0, Qt::AlignTop);
    names->addWidget(name_, 0, 1);
    names->addWidget(make_label(say(text::PROCESS_NAME_DETAIL), TextRole::HINT), 1, 1);
    names->setContentsMargins(0, 0, 0, measure::GAP - measure::NEAR);
    name_block_->setLayout(names);

    refresh_->setFixedWidth(NUMBER_WIDTH);
    auto* folder_row = new QHBoxLayout;
    folder_row->setSpacing(measure::NEAR);
    folder_row->addWidget(folder_, 1);
    folder_row->addWidget(change);
    auto* grid = make_side_grid();
    grid->setVerticalSpacing(measure::GAP - measure::NEAR);
    grid->addWidget(field_name(text::REFRESH_RATE), 0, 0);
    auto* rate_row = new QHBoxLayout;
    rate_row->setSpacing(measure::NEAR);
    rate_row->addWidget(refresh_);
    rate_row->addWidget(make_label(say(text::REFRESH_DETAIL), TextRole::HINT), 1);
    grid->addLayout(rate_row, 0, 1);
    grid->addWidget(field_name(text::REPORT_FOLDER), 1, 0);
    grid->addLayout(folder_row, 1, 1);
    auto* sharing = new QVBoxLayout;
    sharing->setSpacing(2);
    sharing->addWidget(redact_);
    sharing->addLayout(under_the_text_of(redact_, make_label(say(text::REDACT_DETAIL), TextRole::HINT)));
    grid->addLayout(sharing, 2, 1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(name_block_);
    layout->addLayout(grid);
}

void CaptureOptions::set_program_names(const QStringList& names) {
    name_->clear();
    name_->addItems(names);
    name_->setCurrentIndex(names.isEmpty() ? -1 : 0);
    if (names.isEmpty()) name_->clearEditText();
}

void CaptureOptions::show_program_name(bool visible) { name_block_->setVisible(visible); }

void CaptureOptions::fill(CaptureRequest& request) const {
    request.process_name = name_->currentText().trimmed();
    request.report_folder = folder_->text();
    request.redact = redact_->isChecked();
    if (refresh_->value() > AUTOMATIC_REFRESH) request.refresh_hz = refresh_->value();
}

void CaptureOptions::choose_folder() {
    const QString chosen = QFileDialog::getExistingDirectory(this, say(text::REPORT_FOLDER), folder_->text());
    if (!chosen.isEmpty()) folder_->setText(chosen);
}

} // namespace stuttometer::launcher
