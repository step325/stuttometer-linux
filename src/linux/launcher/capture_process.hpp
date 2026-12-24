#pragma once

// The running capture: started as root through the privileged starter, stopped with SIGINT once the
// program has become the user's own process.

#include <csignal>
#include <functional>

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QTimer>

#include "linux/launcher/output_terminal.hpp"
#include "linux/launcher/programs.hpp"

namespace stuttometer::launcher {

enum class CaptureState { IDLE, STARTING, RUNNING, STOPPING, ENDED };

enum class CaptureEnd {
    NORMAL,           // 0
    FAILED,           // 1, and any code that has no meaning of its own
    BAD_OPTIONS,      // 2
    SYSTEM_PROBLEM,   // 3
    ANTI_CHEAT,       // 4
    UNDETERMINED,     // 5
    DISMISSED,        // 126 of pkexec: the user closed the question
    NOT_AUTHORIZED,   // 127 of pkexec
    STARTER_MISSING,  // pkexec could not be started
    INTERRUPTED,      // ended by a signal
};

CaptureEnd interpret_exit(int exit_code, QProcess::ExitStatus status) noexcept;

class CaptureProcess : public QObject {
    Q_OBJECT

public:
    using SignalSender = std::function<int(pid_t, int)>;  // kill(); only tests put another one here

    explicit CaptureProcess(QObject* parent = nullptr, SignalSender send_signal = ::kill);
    ~CaptureProcess() override;

    bool start(const Programs& programs, const QStringList& arguments);  // false while one is running
    void stop();         // repeats until the signal is accepted: root's process refuses it
    void force_stop();   // SIGKILL; the kernel removes the probes with the process

    CaptureState state() const noexcept { return state_; }
    bool is_active() const noexcept;

signals:
    void state_changed(stuttometer::launcher::CaptureState state);
    void output_received(const QString& text);
    void stop_is_slow();
    void ended(stuttometer::launcher::CaptureEnd end);

private:
    void set_state(CaptureState state);
    void handle_output(const QString& text);
    void try_to_stop();
    void finish(CaptureEnd end);

    const SignalSender send_signal_;
    QProcess process_;
    OutputTerminal terminal_;
    QTimer stop_timer_;
    QElapsedTimer stopping_since_;
    CaptureState state_{CaptureState::IDLE};
    bool signal_accepted_{false};
    bool slow_reported_{false};
};

} // namespace stuttometer::launcher
