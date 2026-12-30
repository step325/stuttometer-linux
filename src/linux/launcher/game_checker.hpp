#pragma once

// Asks the program about many games, one after the other, without blocking the window.

#include <QList>
#include <QObject>

#include "linux/launcher/game_verdict.hpp"
#include "linux/launcher/program_query.hpp"

namespace stuttometer::launcher {

class GameChecker : public QObject {
    Q_OBJECT

public:
    explicit GameChecker(QString capture_program, QObject* parent = nullptr);

    void check(const CheckTarget& target);        // after those that wait
    void check_first(const CheckTarget& target);  // before those that wait
    void set_paused(bool paused);                 // the check that runs goes on to its end

signals:
    void answered(const stuttometer::launcher::GameVerdict& verdict);

private:
    void start_next();

    QString program_;
    ProgramQuery query_;
    QList<CheckTarget> waiting_;
    CheckTarget current_;
    bool busy_{false};
    bool paused_{false};
};

} // namespace stuttometer::launcher
