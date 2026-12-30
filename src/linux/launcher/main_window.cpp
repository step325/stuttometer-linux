#include "linux/launcher/main_window.hpp"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QUrl>

#include "linux/launcher/files.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int DISCLAIMER_TIMEOUT_MS = 10'000;

// From the program itself: a desktop that is running may not notice a new icon in its theme until the next login.
QIcon program_icon() {
    QIcon icon;
    for (const char* size : {"32", "64", "128"}) icon.addFile(QStringLiteral(":/icons/stuttometer-%1.png").arg(QLatin1String(size)));
    return icon;
}

const char* title_of(FrameMode mode) {
    switch (mode) {
        case FrameMode::PROBE: return text::CAPTURE_WITH_PROBE;
        case FrameMode::KERNEL: return text::CAPTURE_WITH_KERNEL;
        case FrameMode::MANGOHUD: break;
    }
    return text::CAPTURE_WITH_MANGOHUD;
}

} // namespace

LauncherSettings LauncherSettings::for_this_user(const QString& launcher_file) {
    return {{find_capture_program(launcher_file), {}}, QDir::homePath(), DisclaimerRecord::default_file(),
            QFile::exists(QStringLiteral("/proc/driver/nvidia/version"))};
}

MainWindow::MainWindow(LauncherSettings settings, QWidget* parent)
    : QMainWindow(parent), settings_(std::move(settings)), record_(settings_.settings_file), pages_(new QStackedWidget),
      disclaimer_(new DisclaimerPage), setup_(new SetupPage(settings_.home, settings_.programs.capture, settings_.has_nvidia_driver)),
      capture_page_(new CapturePage) {
    setWindowTitle(say(text::WINDOW_TITLE));
    setWindowIcon(program_icon());
    resize(1024, 768);
    setMinimumSize(820, 560);
    for (QWidget* page : std::initializer_list<QWidget*>{disclaimer_, setup_, capture_page_}) pages_->addWidget(page);
    setCentralWidget(pages_);
    connect(disclaimer_, &DisclaimerPage::accepted, this, [this] {
        (void)record_.accept(disclaimer_text_);  // not saved: it is asked again next time
        enter();
    });
    connect(disclaimer_, &DisclaimerPage::closed, this, [this] { pages_->setCurrentWidget(setup_); });
    connect(setup_, &SetupPage::disclaimer_requested, this, [this] {
        disclaimer_->show_again();
        pages_->setCurrentWidget(disclaimer_);
    });
    connect(setup_, &SetupPage::start_requested, this, &MainWindow::start_capture);
    connect_capture();

    if (settings_.programs.capture.isEmpty()) {
        disclaimer_->show_failure(say(text::PROGRAM_MISSING));
        return;
    }
    connect(&disclaimer_query_, &ProgramQuery::finished, this, &MainWindow::handle_disclaimer);
    disclaimer_query_.start(settings_.programs.capture, {"--disclaimer"}, DISCLAIMER_TIMEOUT_MS);
}

void MainWindow::connect_capture() {
    connect(&capture_, &CaptureProcess::state_changed, capture_page_, &CapturePage::show_state);
    connect(&capture_, &CaptureProcess::state_changed, setup_, [this] { setup_->pause_checks(capture_.is_active()); });
    connect(&capture_, &CaptureProcess::output_received, capture_page_, &CapturePage::add_output);
    connect(&capture_, &CaptureProcess::stop_is_slow, capture_page_, &CapturePage::show_slow_stop);
    connect(&capture_, &CaptureProcess::ended, this, &MainWindow::handle_end);
    connect(&report_folder_, &ReportFolder::report_added, capture_page_, &CapturePage::add_report);
    connect(capture_page_, &CapturePage::stop_requested, &capture_, &CaptureProcess::stop);
    connect(capture_page_, &CapturePage::force_requested, &capture_, &CaptureProcess::force_stop);
    connect(capture_page_, &CapturePage::closed, this, [this] { pages_->setCurrentWidget(setup_); });
    connect(capture_page_, &CapturePage::folder_requested, this,
            [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(report_folder_.folder())); });
}

void MainWindow::handle_disclaimer(int exit_code, const QByteArray& output) {
    disclaimer_text_ = exit_code == 0 ? QString::fromUtf8(output).trimmed() : QString();
    if (disclaimer_text_.isEmpty()) {
        disclaimer_->show_failure(say(text::DISCLAIMER_MISSING));
        return;
    }
    disclaimer_->ask(disclaimer_text_);
    if (record_.is_accepted(disclaimer_text_)) enter();
}

void MainWindow::enter() {
    is_accepted_ = true;
    pages_->setCurrentWidget(setup_);
    setup_->load_games();
}

void MainWindow::start_capture(CaptureRequest request, const QString& game_name) {
    request.disclaimer_accepted = is_accepted_;
    const CaptureCommand command = build_capture_command(request);
    if (command.refusal != CommandRefusal::NONE) {
        setup_->show_problem(say(text_of(command.refusal)));
        return;
    }
    if (!create_private_folder(request.report_folder)) {
        setup_->show_problem(say(text::REFUSED_FOLDER));
        return;
    }
    if (request.mode == FrameMode::MANGOHUD && !create_private_folder(mangohud_log_folder(settings_.home))) {
        setup_->show_problem(say(text::REFUSED_LOG_FOLDER));
        return;
    }
    if (capture_.is_active()) return;
    if (!is_safe_for_root(settings_.programs.capture)) {
        setup_->show_problem(say(text::REFUSED_PROGRAM));
        return;
    }
    captured_ = request.target;
    arguments_ = command.arguments;
    capture_page_->begin(say(title_of(request.mode)).arg(game_name), request.target.pid > 0);
    report_folder_.start(request.report_folder);
    pages_->setCurrentWidget(capture_page_);
    if (!capture_.start(settings_.programs, command.arguments)) handle_end(CaptureEnd::FAILED);
}

void MainWindow::handle_end(CaptureEnd end) {
    report_folder_.stop();
    // The line gives the program to root too, and the question for the password may have been open for long.
    const bool offers_line = can_use_terminal(end) && is_safe_for_root(settings_.programs.capture);
    capture_page_->show_end(end, offers_line ? as_terminal_line(settings_.programs.capture, arguments_) : QString());
    if (end == CaptureEnd::ANTI_CHEAT || end == CaptureEnd::UNDETERMINED) {
        setup_->set_verdict(GameVerdict::from_refused_capture(captured_, end == CaptureEnd::ANTI_CHEAT ? 4 : 5));
    }
    if (is_closing_) close();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!capture_.is_active()) {
        event->accept();
        return;
    }
    is_closing_ = true;
    capture_.stop();
    event->ignore();
}

} // namespace stuttometer::launcher
