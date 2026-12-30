#pragma once

#include <QLabel>
#include <QRadioButton>
#include <QWidget>

#include "linux/launcher/capture_command.hpp"

namespace stuttometer::launcher {

// With a probe, from the kernel or with MangoHud. The first barrier: the probe can be chosen only when the verdict allows it.
class ModeChooser : public QWidget {
    Q_OBJECT

public:
    explicit ModeChooser(bool has_nvidia_driver, QWidget* parent = nullptr);

    void set_verdict(const GameVerdict& verdict);  // also chooses the usual mode for it
    void choose(FrameMode mode);                   // only one that can be chosen
    FrameMode mode() const;

signals:
    void chosen_by_user(stuttometer::launcher::FrameMode mode);

private:
    QWidget* make_steps();
    QRadioButton* button_of(FrameMode mode) const;

    QRadioButton* probe_;
    QRadioButton* kernel_;  // only the requests of the NVIDIA driver are known
    QRadioButton* mangohud_;
    QLabel* probe_detail_;
    QWidget* steps_;
};

QString mangohud_launch_options();
QString mangohud_log_folder(const QString& home);

} // namespace stuttometer::launcher
