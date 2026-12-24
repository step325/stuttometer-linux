#include "linux/launcher/widgets.hpp"

#include <QClipboard>
#include <QEvent>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QRadioButton>
#include <QStyle>
#include <QTimer>

#include "linux/launcher/look.hpp"
#include "linux/launcher/strings.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int COPIED_MS = 2000;
constexpr double TITLE_SCALE = 1.7;
constexpr int LONGEST_WORD = 24;

// Follows a change between light and dark while the window is open.
class QuietLabel : public QLabel {
public:
    explicit QuietLabel(const QString& text) : QLabel(text) { apply_color(); }

protected:
    void changeEvent(QEvent* event) override {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::PaletteChange) apply_color();
    }

private:
    void apply_color() {
        QPalette own;  // of this one color only: the others keep following the theme
        own.setColor(QPalette::WindowText, quiet(QGuiApplication::palette(), QPalette::WindowText, QPalette::Window));
        if (palette().color(QPalette::WindowText) != own.color(QPalette::WindowText)) setPalette(own);
    }
};

void copy_with_feedback(QPushButton* button, const QString& text) {
    QGuiApplication::clipboard()->setText(text);
    const QString copied = say(text::COPIED);
    if (button->text() == copied) return;
    const QString before = button->text();
    button->setText(copied);
    QTimer::singleShot(COPIED_MS, button, [button, before] { button->setText(before); });
}

} // namespace

QLabel* make_label(const QString& text, TextRole role, const char* object_name) {
    QLabel* label = role == TextRole::HINT ? new QuietLabel(text) : new QLabel(text);
    label->setObjectName(QLatin1String(object_name));
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    QFont font = label->font();
    if (role == TextRole::TITLE) font.setPointSizeF(font.pointSizeF() * TITLE_SCALE);
    if (role == TextRole::TITLE || role == TextRole::HEADING) font.setWeight(QFont::DemiBold);
    label->setFont(font);
    return label;
}

QPushButton* make_button(const QString& text, const char* object_name) {
    auto* button = new QPushButton(text);
    button->setObjectName(QLatin1String(object_name));
    button->setMinimumSize(button->sizeHint().width() + 24, measure::CONTROL);
    button->setAutoDefault(false);
    return button;
}

QWidget* make_copy_row(QLineEdit* line, const QString& button_text, const char* button_name) {
    line->setReadOnly(true);
    line->setFocusPolicy(Qt::ClickFocus);  // focus by itself would select it and show its end
    line->setMinimumHeight(measure::CONTROL);
    line->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    line->setCursorPosition(0);
    auto* copy = make_button(button_text, button_name);
    QObject::connect(copy, &QPushButton::clicked, copy, [copy, line] { copy_with_feedback(copy, line->text()); });
    auto* block = new QWidget;
    auto* row = new QHBoxLayout(block);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(measure::NEAR);
    row->addWidget(line, 1);
    row->addWidget(copy);
    return block;
}

QGridLayout* make_side_grid() {
    auto* grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(0);
    grid->setVerticalSpacing(measure::NEAR);
    grid->setColumnMinimumWidth(0, measure::SIDE_COLUMN);
    grid->setColumnStretch(1, 1);
    return grid;
}

QLabel* make_side_name(const char* text) {
    QLabel* label = make_label(say(text), TextRole::HEADING);
    label->setFixedWidth(measure::SIDE_COLUMN);
    return label;
}

QHBoxLayout* under_the_text_of(const QAbstractButton* button, QWidget* widget) {
    const bool is_radio = qobject_cast<const QRadioButton*>(button) != nullptr;
    const QStyle* style = button->style();
    const int left = style->pixelMetric(is_radio ? QStyle::PM_ExclusiveIndicatorWidth : QStyle::PM_IndicatorWidth) +
                     style->pixelMetric(is_radio ? QStyle::PM_RadioButtonLabelSpacing : QStyle::PM_CheckBoxLabelSpacing);
    auto* row = new QHBoxLayout;
    row->setContentsMargins(left, 0, 0, 0);
    row->addWidget(widget);
    return row;
}

QString breakable(const QString& text) {
    QString result;
    int word = 0;
    for (const QChar c : text) {
        word = c.isSpace() ? 0 : word + 1;
        if (word > LONGEST_WORD && !c.isLowSurrogate() && !c.isMark()) {
            result += QChar(0x200B);  // no width, but a line may end here
            word = 1;
        }
        result += c;
    }
    return result;
}

} // namespace stuttometer::launcher
