#pragma once

#include <QLabel>
#include <QRadioButton>
#include <QWidget>

#include "linux/launcher/capture_command.hpp"

namespace stuttometer::launcher {

// With or without a probe. The first barrier: the probe can be chosen only when the verdict allows it.
class ModeChooser : public QWidget {
    Q_OBJECT

public:
    explicit ModeChooser(QWidget* parent = nullptr);

    void set_verdict(const GameVerdict& verdict);  // also chooses the usual mode for it
    FrameMode mode() const;

private:
    QWidget* make_steps();

    QRadioButton* probe_;
    QRadioButton* mangohud_;
    QLabel* probe_detail_;
    QWidget* steps_;
};

QString mangohud_launch_options();
QString mangohud_log_folder(const QString& home);

} // namespace stuttometer::launcher
