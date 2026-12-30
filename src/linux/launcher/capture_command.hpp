#pragma once

// Builds the command line of a capture. The second barrier after the window: a command with a probe
// comes out only with a verdict that allows it, for the same game.

#include <optional>

#include <QString>
#include <QStringList>

#include "linux/launcher/game_verdict.hpp"

namespace stuttometer::launcher {

enum class FrameMode { PROBE, KERNEL, MANGOHUD };

struct CaptureRequest {
    bool disclaimer_accepted{false};
    CheckTarget target;
    GameVerdict verdict;
    FrameMode mode{FrameMode::MANGOHUD};
    QString process_name;              // for --target-process, unused with a process id
    std::optional<double> refresh_hz;  // empty: the program detects it
    QString report_folder;
    bool redact{false};
};

enum class CommandRefusal {
    NONE,
    DISCLAIMER_NOT_ACCEPTED,
    VERDICT_MISSING,    // none yet, or that of another game
    PROBE_NOT_ALLOWED,
    BAD_PROCESS_NAME,
    BAD_REFRESH_RATE,
    BAD_REPORT_FOLDER,
};

struct CaptureCommand {
    CommandRefusal refusal{CommandRefusal::NONE};
    QStringList arguments;  // empty when refused
};

CaptureCommand build_capture_command(const CaptureRequest& request);

// The same command for a terminal, every word quoted for POSIX shells and for fish. Text only: the launcher never runs it.
QString as_terminal_line(const QString& program, const QStringList& arguments);

} // namespace stuttometer::launcher
