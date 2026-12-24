#pragma once

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>

#include "linux/launcher/look.hpp"

namespace stuttometer::launcher {

void draw_sign(QPainter& painter, const QRectF& place, Sign sign, const BandColors& colors);

// The first thing to read on a page, from edge to edge at its top: a sign, one sentence and what follows from it.
class SignBand : public QFrame {
    Q_OBJECT

public:
    // The labels are named PREFIX_title, PREFIX_detail and PREFIX_message.
    explicit SignBand(const QString& prefix, QWidget* parent = nullptr);

    void show_sign(Sign sign, const QString& title, const QString& detail, const QString& message = {});
    void set_detail(const QString& detail);
    void add_button(QWidget* button);
    Sign sign() const noexcept { return sign_; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void apply_colors();

    Sign sign_{Sign::PLAIN};
    QLabel* title_;
    QLabel* detail_;
    QLabel* message_;
    QHBoxLayout* row_;
};

} // namespace stuttometer::launcher
