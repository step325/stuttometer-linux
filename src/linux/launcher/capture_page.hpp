#pragma once

#include <QCheckBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QWidget>

#include "linux/launcher/capture_messages.hpp"
#include "linux/launcher/capture_texts.hpp"
#include "linux/launcher/sign_band.hpp"
#include "linux/launcher/stutter_panel.hpp"

namespace stuttometer::launcher {

// The running capture and, after it, how it ended.
class CapturePage : public QWidget {
    Q_OBJECT

public:
    explicit CapturePage(QWidget* parent = nullptr);

    void begin(const QString& description, bool is_process);  // is_process: chosen among the running programs
    void show_state(CaptureState state);
    void show_slow_stop();
    // terminal_line: for an end that leaves the terminal as a way; empty when the program must not be started.
    void show_end(CaptureEnd end, const QString& terminal_line);
    void add_output(const QString& text);
    void add_report(const ReportEntry& entry) { stutters_->add(entry); }

signals:
    void stop_requested();
    void force_requested();
    void folder_requested();
    void closed();

private:
    QWidget* make_foot();

    SignBand* band_;
    QPushButton* stop_;
    QPushButton* force_;
    QPushButton* back_;
    QLineEdit* line_;
    QWidget* line_block_;
    StutterPanel* stutters_;
    QCheckBox* shows_messages_;
    QPlainTextEdit* output_;
    QString description_;
    CaptureMessages messages_;
    bool is_process_{false};
};

} // namespace stuttometer::launcher
