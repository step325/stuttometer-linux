#pragma once

#include <functional>

#include <QObject>

namespace stuttometer::launcher {

// SIGINT, SIGTERM and SIGHUP (end of the session, Ctrl+C) close the window as the user would, so that a
// running capture is stopped and not left behind. One object at a time.
class QuitSignals : public QObject {
    Q_OBJECT

public:
    QuitSignals(QObject* parent, std::function<void()> quit);
    ~QuitSignals() override;
};

} // namespace stuttometer::launcher
