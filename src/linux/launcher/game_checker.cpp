#include "linux/launcher/game_checker.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int CHECK_TIMEOUT_MS = 60'000;  // half a million files on a slow disk

} // namespace

GameChecker::GameChecker(QString capture_program, QObject* parent) : QObject(parent), program_(std::move(capture_program)) {
    connect(&query_, &ProgramQuery::finished, this, [this](int exit_code, const QByteArray& output) {
        busy_ = false;
        const GameVerdict verdict = GameVerdict::from_answer(current_, exit_code, output);
        start_next();
        emit answered(verdict);
    });
}

void GameChecker::check(const CheckTarget& target) {
    if ((busy_ && current_ == target) || waiting_.contains(target)) return;
    waiting_.append(target);
    start_next();
}

void GameChecker::check_first(const CheckTarget& target) {
    if (busy_ && current_ == target) return;
    waiting_.removeAll(target);
    waiting_.prepend(target);
    start_next();
}

void GameChecker::set_paused(bool paused) {
    paused_ = paused;
    start_next();
}

void GameChecker::start_next() {
    if (paused_ || busy_ || waiting_.isEmpty()) return;
    busy_ = true;
    current_ = waiting_.takeFirst();
    const QStringList arguments = current_.pid > 0 ? QStringList{"--check-pid", QString::number(current_.pid)}
                                                   : QStringList{"--check-game", current_.folder};
    query_.start(program_, arguments, CHECK_TIMEOUT_MS);
}

} // namespace stuttometer::launcher
