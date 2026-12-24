#include "linux/launcher/capture_process.hpp"

#include <unistd.h>

namespace stuttometer::launcher {

namespace {

constexpr int STOP_INTERVAL_MS = 250;
constexpr qint64 SLOW_STOP_MS = 10'000;

} // namespace

CaptureEnd interpret_exit(int exit_code, QProcess::ExitStatus status) noexcept {
    if (status != QProcess::NormalExit) return CaptureEnd::INTERRUPTED;
    switch (exit_code) {
        case 0: return CaptureEnd::NORMAL;
        case 2: return CaptureEnd::BAD_OPTIONS;
        case 3: return CaptureEnd::SYSTEM_PROBLEM;
        case 4: return CaptureEnd::ANTI_CHEAT;
        case 5: return CaptureEnd::UNDETERMINED;
        case 126: return CaptureEnd::DISMISSED;
        case 127: return CaptureEnd::NOT_AUTHORIZED;
        default: return CaptureEnd::FAILED;
    }
}

CaptureProcess::CaptureProcess(QObject* parent, SignalSender send_signal)
    : QObject(parent), send_signal_(std::move(send_signal)) {
    process_.setStandardInputFile(QProcess::nullDevice());
    stop_timer_.setInterval(STOP_INTERVAL_MS);
    connect(&stop_timer_, &QTimer::timeout, this, &CaptureProcess::try_to_stop);
    connect(&terminal_, &OutputTerminal::text_received, this, &CaptureProcess::handle_output);
    connect(&process_, &QProcess::finished, this, [this](int exit_code, QProcess::ExitStatus status) {
        finish(interpret_exit(exit_code, status));
    });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(CaptureEnd::STARTER_MISSING);
    });
}

CaptureProcess::~CaptureProcess() {
    process_.disconnect(this);
    if (process_.state() == QProcess::NotRunning) return;
    send_signal_(static_cast<pid_t>(process_.processId()), SIGINT);
    process_.waitForFinished(3000);
}

bool CaptureProcess::is_active() const noexcept {
    return state_ != CaptureState::IDLE && state_ != CaptureState::ENDED;
}

bool CaptureProcess::start(const Programs& programs, const QStringList& arguments) {
    if (is_active() || !terminal_.open()) return false;
    signal_accepted_ = slow_reported_ = false;
    // Between fork and exec: only what is safe in a signal handler.
    process_.setChildProcessModifier([fd = terminal_.child_end()] {
        ::dup2(fd, STDOUT_FILENO);
        ::dup2(fd, STDERR_FILENO);
    });
    set_state(CaptureState::STARTING);
    process_.start(programs.starter.program, programs.starter.arguments + QStringList{programs.capture} + arguments);
    terminal_.close_child_end();
    return true;
}

void CaptureProcess::stop() {
    if (!is_active() || state_ == CaptureState::STOPPING) return;
    set_state(CaptureState::STOPPING);
    stopping_since_.start();
    stop_timer_.start();
    try_to_stop();
}

void CaptureProcess::try_to_stop() {
    const auto pid = static_cast<pid_t>(process_.processId());
    // pkexec becomes the program, so the process id is the same. It belongs to root until the
    // programs are loaded, and then to the user.
    if (!signal_accepted_ && pid > 0) signal_accepted_ = send_signal_(pid, SIGINT) == 0;
    if (!slow_reported_ && stopping_since_.elapsed() >= SLOW_STOP_MS) {
        slow_reported_ = true;
        emit stop_is_slow();
    }
}

void CaptureProcess::force_stop() {
    const auto pid = static_cast<pid_t>(process_.processId());
    if (state_ == CaptureState::STOPPING && pid > 0) send_signal_(pid, SIGKILL);
}

void CaptureProcess::handle_output(const QString& text) {
    // The first words of the program itself, and not of pkexec: the question has been answered.
    if (state_ == CaptureState::STARTING && text.contains("[STUTTOMETER]")) set_state(CaptureState::RUNNING);
    emit output_received(text);
}

void CaptureProcess::set_state(CaptureState state) {
    state_ = state;
    emit state_changed(state);
}

void CaptureProcess::finish(CaptureEnd end) {
    if (!is_active()) return;
    stop_timer_.stop();
    terminal_.read_rest();
    set_state(CaptureState::ENDED);
    emit ended(end);
}

} // namespace stuttometer::launcher
