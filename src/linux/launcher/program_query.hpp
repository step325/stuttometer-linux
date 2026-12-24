#pragma once

// Runs stuttometer as the user for a short answer: --disclaimer, --check-game, --check-pid.

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>

namespace stuttometer::launcher {

class ProgramQuery : public QObject {
    Q_OBJECT

public:
    explicit ProgramQuery(QObject* parent = nullptr);
    ~ProgramQuery() override;

    // One at a time: ignored until the last answer has been given. The answer always comes later, never from inside this call.
    void start(const QString& program, const QStringList& arguments, int timeout_ms);

signals:
    // exit_code is -1 when it could not start, crashed, wrote too much or took too long.
    void finished(int exit_code, const QByteArray& output);

private:
    void read_output();
    void finish(int exit_code);

    // A new one for each query: nothing that an old process still says can belong to the next question.
    QProcess* process_{nullptr};
    QTimer timeout_;
    QByteArray output_;
    bool active_{false};
};

} // namespace stuttometer::launcher
