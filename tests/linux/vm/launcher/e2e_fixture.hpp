#pragma once

// What the end to end test needs around the window: the fake game as a process, its graphics code in memory, and
// the processes of the capture.

#include <QtTest>

#include <QProcess>

#include <csignal>

namespace e2e {

constexpr char BREAKPOINT = '\xcc';

inline QByteArray read_all(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Process ids of the programs with this name; zombies do not count.
inline QList<qint64> processes(const QByteArray& name) {
    QList<qint64> found;
    for (const QString& id : QDir("/proc").entryList(QDir::Dirs)) {
        bool is_number = false;
        const qint64 pid = id.toLongLong(&is_number);
        if (!is_number || read_all("/proc/" + id + "/comm").trimmed() != name.first(std::min<qsizetype>(name.size(), 15))) continue;
        if (!read_all("/proc/" + id + "/status").contains("State:\tZ")) found += pid;
    }
    return found;
}

inline bool is_capture_gone() {
    return processes("stuttometer").isEmpty() && processes("stuttometer-vkprobe").isEmpty() && processes("pkexec").isEmpty();
}

// One line of /proc/PID/status, without its name.
inline QByteArray status_of(qint64 pid, const QByteArray& name) {
    for (const QByteArray& line : read_all(QString("/proc/%1/status").arg(pid)).split('\n')) {
        if (line.startsWith(name + ":")) return line.mid(name.size() + 1).simplified();
    }
    return {};
}

// The fake game, paused before its first frame. It is a child of the test, which may therefore read its memory.
class Game {
public:
    Game(const QString& folder, const QStringList& options, const QString& truth) {
        process_.setProcessChannelMode(QProcess::ForwardedChannels);
        process_.start(folder + "/fake_game", QStringList{"--wait-stop", "--threads", "--fps", "60", "--present-us", "2000", "--present-via",
                                                          "procaddr", "--out", truth} + options);
    }
    ~Game() {
        process_.kill();
        process_.waitForFinished(5000);
    }
    qint64 pid() const { return process_.processId(); }
    bool is_paused() const { return status_of(pid(), "State").startsWith("T"); }
    void play() const { ::kill(static_cast<pid_t>(pid()), SIGCONT); }
    bool is_running() const { return process_.state() == QProcess::Running; }
    bool ended_well() { return process_.waitForFinished(20'000) && process_.exitStatus() == QProcess::NormalExit && process_.exitCode() == 0; }

    // All code of the graphics libraries: a probe changes a byte of it.
    QByteArray graphics_code() const {
        QByteArray code;
        QFile memory(QString("/proc/%1/mem").arg(pid()));
        if (!memory.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) return code;
        for (const QByteArray& line : read_all(QString("/proc/%1/maps").arg(pid())).split('\n')) {
            if (!line.contains(" r-xp ") || !line.contains("libfake")) continue;
            const QList<QByteArray> range = line.split(' ').front().split('-');
            const qint64 start = range[0].toLongLong(nullptr, 16), end = range[1].toLongLong(nullptr, 16);
            if (memory.seek(start)) code += memory.read(end - start);
        }
        return code;
    }

private:
    QProcess process_;
};

// Bytes that a breakpoint replaced.
inline int probes_between(const QByteArray& before, const QByteArray& now) {
    int count = 0;
    for (qsizetype i = 0; i < std::min(before.size(), now.size()); ++i) count += before[i] != now[i] && now[i] == BREAKPOINT;
    return count;
}

} // namespace e2e
