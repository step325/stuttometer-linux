#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QWidget>

#include "linux/launcher/capture_command.hpp"

namespace stuttometer::launcher {

// Program name, refresh rate, folder of the reports, redaction.
class CaptureOptions : public QWidget {
    Q_OBJECT

public:
    explicit CaptureOptions(const QString& report_folder, QWidget* parent = nullptr);

    void set_program_names(const QStringList& names);  // best guess first
    void set_program_name(const QString& name) { name_->setEditText(name); }
    QString program_name() const { return name_->currentText(); }
    void show_program_name(bool visible);              // a running game is known by its process id
    void fill(CaptureRequest& request) const;

private:
    void choose_folder();

    QWidget* name_block_;
    QComboBox* name_;
    QDoubleSpinBox* refresh_;
    QLineEdit* folder_;
    QCheckBox* redact_;
};

} // namespace stuttometer::launcher
