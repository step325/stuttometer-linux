#include "linux/launcher/sign_band.hpp"

#include <QEvent>
#include <QGuiApplication>
#include <QVBoxLayout>

#include "linux/launcher/widgets.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int SIGN_SIZE = 56;

void draw_question(QPainter& painter, const QRectF& place, const BandColors& colors) {
    const double width = place.width();
    const double edge = width * 0.04;  // half of the pen, which makes the corners round
    const QPolygonF triangle{{place.center().x(), place.top() + edge}, {place.right() - edge, place.bottom() - 2 * edge},
                             {place.left() + edge, place.bottom() - 2 * edge}};
    painter.setPen(QPen(colors.text, 2 * edge, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(colors.text);
    painter.drawPolygon(triangle);
    QFont font = painter.font();
    font.setPixelSize(static_cast<int>(width * 0.62));
    font.setWeight(QFont::Bold);
    painter.setFont(font);
    painter.setPen(colors.back);
    painter.drawText(place.adjusted(0, width * 0.24, 0, 0), Qt::AlignCenter, QStringLiteral("?"));
}

} // namespace

void draw_sign(QPainter& painter, const QRectF& place, Sign sign, const BandColors& colors) {
    const double width = place.width();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(colors.text);
    if (sign == Sign::STOP) {
        painter.drawEllipse(place);
        painter.setBrush(colors.back);
        painter.drawRect(QRectF(place.left() + width * 0.2, place.center().y() - width * 0.09, width * 0.6, width * 0.18));
    } else if (sign == Sign::DOUBT) {
        draw_question(painter, place, colors);
    } else if (sign == Sign::OPEN) {
        const double pen = width * 0.1;
        painter.setPen(QPen(colors.text, pen));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(place.adjusted(pen, pen, -pen, -pen));
    } else if (sign == Sign::WAITING) {
        for (const double x : {0.18, 0.5, 0.82}) painter.drawEllipse(QPointF(place.left() + width * x, place.center().y()), width * 0.09, width * 0.09);
    }
    painter.restore();
}

SignBand::SignBand(const QString& prefix, QWidget* parent)
    : QFrame(parent), title_(make_label({}, TextRole::TITLE)), detail_(make_label({})), message_(make_label({})), row_(new QHBoxLayout(this)) {
    setObjectName(prefix + "_band");
    title_->setObjectName(prefix + "_title");
    detail_->setObjectName(prefix + "_detail");
    message_->setObjectName(prefix + "_message");
    message_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* texts = new QVBoxLayout;
    texts->setSpacing(measure::NEAR);
    for (QLabel* label : {title_, detail_, message_}) texts->addWidget(label);
    row_->setSpacing(measure::NEAR);
    row_->addLayout(texts, 1);
    show_sign(Sign::PLAIN, {}, {});
}

void SignBand::show_sign(Sign sign, const QString& title, const QString& detail, const QString& message) {
    sign_ = sign;
    title_->setText(breakable(title));
    set_detail(detail);
    message_->setText(breakable(message));
    message_->setVisible(!message.isEmpty());
    const int left = sign == Sign::PLAIN ? measure::MARGIN : measure::MARGIN + measure::SIDE_COLUMN;
    row_->setContentsMargins(left, measure::MARGIN, measure::MARGIN, measure::MARGIN);
    apply_colors();
}

void SignBand::set_detail(const QString& detail) {
    detail_->setText(detail);
    detail_->setVisible(!detail.isEmpty());
}

void SignBand::add_button(QWidget* button) { row_->addWidget(button, 0, Qt::AlignVCenter); }

void SignBand::apply_colors() {
    const BandColors colors = band_colors(sign_, QGuiApplication::palette());
    for (QLabel* label : {title_, detail_, message_}) {
        QPalette palette;
        palette.setColor(QPalette::WindowText, label == message_ ? mix(colors.text, colors.back, 0.15) : colors.text);
        label->setPalette(palette);
    }
    update();
}

void SignBand::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) apply_colors();
}

void SignBand::paintEvent(QPaintEvent*) {
    const BandColors colors = band_colors(sign_, QGuiApplication::palette());
    QPainter painter(this);
    painter.fillRect(rect(), colors.back);
    if (sign_ == Sign::PLAIN || sign_ == Sign::OPEN || sign_ == Sign::WAITING) {
        painter.fillRect(QRect(0, height() - 1, width(), 1), hairline(palette(), QPalette::Window));
    }
    draw_sign(painter, QRectF(measure::MARGIN, (height() - SIGN_SIZE) / 2.0, SIGN_SIZE, SIGN_SIZE), sign_, colors);
}

} // namespace stuttometer::launcher
