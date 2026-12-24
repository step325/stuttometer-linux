#include "linux/launcher/program_query.hpp"

namespace stuttometer::launcher {

namespace {

constexpr qsizetype MAX_OUTPUT = 1024 * 1024;

} // namespace

ProgramQuery::ProgramQuery(QObject* parent) : QObject(parent) {
    timeout_.setSingleShot(true);
    connect(&timeout_, &QTimer::timeout, this, [this] { finish(-1); });
}

ProgramQuery::~ProgramQuery() {
    for (QProcess* process : findChildren<QProcess*>()) {  // also those that were given up
        process->disconnect();
        process->kill();
        process->waitForFinished(1000);
    }
}

void ProgramQuery::start(const QString& program, const QStringList& arguments, int timeout_ms) {
    if (active_) return;
    active_ = true;
    process_ = new QProcess(this);
    process_->setStandardInputFile(QProcess::nullDevice());
    process_->setStandardErrorFile(QProcess::nullDevice());
    connect(process_, &QProcess::readyReadStandardOutput, this, &ProgramQuery::read_output);
    connect(process_, &QProcess::finished, this, [this](int exit_code, QProcess::ExitStatus status) {
        read_output();
        finish(status == QProcess::NormalExit ? exit_code : -1);
    });
    connect(process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(-1);
    });
    timeout_.start(timeout_ms);
    process_->start(program, arguments, QIODevice::ReadOnly);
}

void ProgramQuery::read_output() {
    if (process_ == nullptr) return;
    output_ += process_->readAllStandardOutput();
    if (output_.size() > MAX_OUTPUT) finish(-1);
}

void ProgramQuery::finish(int exit_code) {
    if (process_ == nullptr) return;
    timeout_.stop();
    QProcess* const old = std::exchange(process_, nullptr);
    old->disconnect(this);
    if (old->state() == QProcess::NotRunning) {
        old->deleteLater();  // it may be the sender of the signal that brought us here
    } else {
        connect(old, &QProcess::finished, old, &QObject::deleteLater);  // not waited for: its disk may hang
        old->kill();
    }
    // Later: a caller may start the next query from the signal.
    QMetaObject::invokeMethod(this, [this, exit_code, output = std::exchange(output_, {})] {
        active_ = false;
        emit finished(exit_code, output);
    }, Qt::QueuedConnection);
}

} // namespace stuttometer::launcher
