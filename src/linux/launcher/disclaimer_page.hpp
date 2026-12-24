#pragma once

#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QWidget>

#include "linux/launcher/sign_band.hpp"

namespace stuttometer::launcher {

// The program's disclaimer and the launcher's own words about anti-cheats: to accept, or to read again.
class DisclaimerPage : public QWidget {
    Q_OBJECT

public:
    explicit DisclaimerPage(QWidget* parent = nullptr);

    void show_failure(const QString& reason);     // no text: nothing can be accepted
    void ask(const QString& program_text);
    void show_again();                            // already accepted

signals:
    void accepted();
    void closed();

private:
    QWidget* make_risks();
    void set_question(bool visible);

    SignBand* band_;
    QLabel* text_;
    QCheckBox* agree_;
    QPushButton* accept_;
    QPushButton* back_;
    QWidget* risks_;
};

} // namespace stuttometer::launcher
