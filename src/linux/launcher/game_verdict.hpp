#pragma once

// What "stuttometer --check-game" or "--check-pid" said about one game. The launcher recognizes nothing
// itself: only a complete and consistent answer of the program can allow a probe.

#include <QByteArray>
#include <QString>

namespace stuttometer::launcher {

struct CheckTarget {
    QString folder;  // for a game that is not running
    qint64 pid{0};   // for a game that is

    bool operator==(const CheckTarget&) const = default;
};

enum class VerdictState { PENDING, NONE_RECOGNIZED, ANTI_CHEAT, UNDETERMINED };

class GameVerdict {
public:
    GameVerdict() = default;  // no answer yet: no probe

    // exit_code is -1 when the program could not run, crashed or took too long.
    static GameVerdict from_answer(const CheckTarget& target, int exit_code, const QByteArray& output);
    // A capture ended with exit code 4 or 5: it knows more than the check of the folder.
    static GameVerdict from_refused_capture(const CheckTarget& target, int exit_code);

    VerdictState state() const noexcept { return state_; }
    bool allows_probe() const noexcept { return state_ == VerdictState::NONE_RECOGNIZED; }
    bool is_from_capture() const noexcept { return is_from_capture_; }
    const CheckTarget& target() const noexcept { return target_; }
    const QString& message() const noexcept { return message_; }    // of the program, cleaned; may be empty
    const QString& findings() const noexcept { return findings_; }  // "BattlEye (BattlEye/BEService.exe)"
    const QString& anti_cheats() const noexcept { return anti_cheats_; }  // "BattlEye", each one once

private:
    CheckTarget target_;
    VerdictState state_{VerdictState::PENDING};
    bool is_from_capture_{false};
    QString message_;
    QString findings_;
    QString anti_cheats_;
};

} // namespace stuttometer::launcher
