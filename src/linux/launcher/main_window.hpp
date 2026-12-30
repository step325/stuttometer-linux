#pragma once

#include <QMainWindow>
#include <QStackedWidget>

#include "linux/launcher/capture_page.hpp"
#include "linux/launcher/disclaimer_page.hpp"
#include "linux/launcher/disclaimer_record.hpp"
#include "linux/launcher/program_query.hpp"
#include "linux/launcher/report_folder.hpp"
#include "linux/launcher/setup_page.hpp"

namespace stuttometer::launcher {

struct LauncherSettings {
    Programs programs;
    QString home;
    QString settings_file;
    bool has_nvidia_driver{false};

    static LauncherSettings for_this_user(const QString& launcher_file);
};

// Leads from the disclaimer to the choice of a game and to the capture.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(LauncherSettings settings, QWidget* parent = nullptr);

    void start_capture(CaptureRequest request, const QString& game_name);
    SetupPage& setup_page() noexcept { return *setup_; }

protected:
    void closeEvent(QCloseEvent* event) override;  // a running capture is stopped first

private:
    void connect_capture();
    void handle_disclaimer(int exit_code, const QByteArray& output);
    void enter();
    void handle_end(CaptureEnd end);

    const LauncherSettings settings_;
    const DisclaimerRecord record_;
    ProgramQuery disclaimer_query_;
    CaptureProcess capture_;
    ReportFolder report_folder_;
    QStackedWidget* pages_;
    DisclaimerPage* disclaimer_;
    SetupPage* setup_;
    CapturePage* capture_page_;
    QString disclaimer_text_;
    CheckTarget captured_;
    QStringList arguments_;  // of the last capture
    bool is_accepted_{false};
    bool is_closing_{false};
};

} // namespace stuttometer::launcher
