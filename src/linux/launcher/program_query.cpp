#include "linux/launcher/program_query.hpp"

namespace stuttometer::launcher {

namespace {

constexpr qsizetype MAX_OUTPUT = 1024 * 1024;

} // namespace

ProgramQuery::ProgramQuery(QObject* parent) : QObject(parent) {
    process_.setStandardInputFile(QProcess::nullDevice());
    process_.setStandardErrorFile(QProcess::nullDevice());
    timeout_.setSingleShot(true);
    connect(&process_, &QProcess::readyReadStandardOutput, this, &ProgramQuery::read_output);
    connect(&process_, &QProcess::finished, this, [this](int exit_code, QProcess::ExitStatus status) {
        read_output();
        finish(status == QProcess::NormalExit ? exit_code : -1);
    });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(-1);
    });
    connect(&timeout_, &QTimer::timeout, this, [this] {
        process_.kill();
        finish(-1);
    });
}

ProgramQuery::~ProgramQuery() {
    process_.disconnect(this);
    if (process_.state() == QProcess::NotRunning) return;
    process_.kill();
    process_.waitForFinished(1000);
}

void ProgramQuery::start(const QString& program, const QStringList& arguments, int timeout_ms) {
    if (active_) return;
    active_ = true;
    output_.clear();
    timeout_.start(timeout_ms);
    if (process_.state() != QProcess::NotRunning) process_.waitForFinished(1000);  // the one killed by a timeout
    process_.start(program, arguments, QIODevice::ReadOnly);
}

void ProgramQuery::read_output() {
    output_ += process_.readAllStandardOutput();
    if (output_.size() > MAX_OUTPUT) {
        process_.kill();
        finish(-1);
    }
}

void ProgramQuery::finish(int exit_code) {
    if (!active_) return;
    active_ = false;
    timeout_.stop();
    // Later: a caller may start the next query from the signal.
    QMetaObject::invokeMethod(this, [this, exit_code, output = std::exchange(output_, {})] { emit finished(exit_code, output); },
                              Qt::QueuedConnection);
}

} // namespace stuttometer::launcher
