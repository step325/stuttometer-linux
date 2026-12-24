#include "linux/launcher/disclaimer_page.hpp"

#include <QHBoxLayout>
#include <QScrollArea>
#include <QVBoxLayout>

#include "linux/launcher/look.hpp"
#include "linux/launcher/strings.hpp"
#include "linux/launcher/widgets.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int TEXT_WIDTH = 620;  // about 80 characters: longer lines are hard to read

} // namespace

DisclaimerPage::DisclaimerPage(QWidget* parent)
    : QWidget(parent), band_(new SignBand("disclaimer")), text_(make_label({}, TextRole::NORMAL, "disclaimer_text")),
      agree_(new QCheckBox(say(text::DISCLAIMER_CHECKBOX))), accept_(make_button(say(text::DISCLAIMER_ACCEPT), "accept_disclaimer")),
      back_(make_button(say(text::BACK_TO_GAMES), "close_disclaimer")), risks_(make_risks()) {
    agree_->setObjectName(QStringLiteral("agree"));
    accept_->setEnabled(false);
    accept_->setDefault(true);
    connect(agree_, &QCheckBox::toggled, accept_, &QPushButton::setEnabled);
    connect(accept_, &QPushButton::clicked, this, &DisclaimerPage::accepted);
    connect(back_, &QPushButton::clicked, this, &DisclaimerPage::closed);

    auto* scroll = new QScrollArea;
    scroll->setWidget(risks_);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setFocusPolicy(Qt::NoFocus);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(band_);
    layout->addWidget(scroll, 1);
    band_->show_sign(Sign::PLAIN, say(text::DISCLAIMER_LOADING), {});
    risks_->hide();
}

QWidget* DisclaimerPage::make_risks() {
    auto* grid = make_side_grid();
    grid->setVerticalSpacing(measure::GAP - measure::NEAR);
    const auto add = [grid](const char* title, QLabel* text) {
        const int row = grid->rowCount();
        grid->addWidget(make_side_name(title), row, 0, Qt::AlignTop);
        grid->addWidget(text, row, 1);
    };
    add(text::RISK_PROBE_TITLE, make_label(say(text::RISK_PROBE), TextRole::NORMAL, "risk_probe"));
    add(text::RISK_CHECK_TITLE, make_label(say(text::RISK_CHECK), TextRole::NORMAL, "risk_check"));
    add(text::RISK_MANGOHUD_TITLE, make_label(say(text::RISK_MANGOHUD), TextRole::NORMAL, "risk_mangohud"));
    add(text::RISK_YOURS_TITLE, text_);
    auto* answer = new QVBoxLayout;
    answer->setSpacing(measure::GAP - measure::NEAR);
    answer->addWidget(agree_);
    answer->addWidget(accept_, 0, Qt::AlignLeft);
    answer->addWidget(back_, 0, Qt::AlignLeft);
    const int row = grid->rowCount();
    grid->addLayout(answer, row, 1);
    grid->setRowStretch(row + 1, 1);
    auto* page = new QWidget;
    page->setLayout(grid);
    page->setMaximumWidth(2 * measure::MARGIN + measure::SIDE_COLUMN + TEXT_WIDTH);
    grid->setContentsMargins(measure::MARGIN, measure::MARGIN, measure::MARGIN, measure::MARGIN);
    return page;
}

void DisclaimerPage::set_question(bool visible) {
    band_->show_sign(Sign::DOUBT, say(text::DISCLAIMER_TITLE), say(text::DISCLAIMER_DETAIL));
    risks_->show();
    agree_->setVisible(visible);
    accept_->setVisible(visible);
    back_->setVisible(!visible);
}

void DisclaimerPage::show_failure(const QString& reason) {
    band_->show_sign(Sign::PLAIN, say(text::CANNOT_START), reason);
    risks_->hide();
}

void DisclaimerPage::ask(const QString& program_text) {
    // The program breaks its lines for a terminal; an empty line still separates paragraphs.
    QString text = program_text.trimmed();
    text.replace("\n\n", QChar(QChar::ParagraphSeparator)).replace('\n', ' ').replace(QChar(QChar::ParagraphSeparator), "\n\n");
    text_->setText(text);
    set_question(true);
    agree_->setFocus();
}

void DisclaimerPage::show_again() {
    set_question(false);
    back_->setFocus();
}

} // namespace stuttometer::launcher
