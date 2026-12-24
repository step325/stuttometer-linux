#include "linux/launcher/report_folder.hpp"

#include <algorithm>

#include <QDir>

#include "linux/launcher/files.hpp"

namespace stuttometer::launcher {

namespace {

constexpr int LOOK_DELAY_MS = 150;  // one look for the files of one stutter
constexpr int MAX_ATTEMPTS = 20;

// "stutto_report_NUMBER_CLOCK.json": the clock gives the order, where dates of files can be equal.
quint64 clock_in(const QString& name) {
    const qsizetype start = name.lastIndexOf('_') + 1;
    return name.mid(start, name.lastIndexOf('.') - start).toULongLong();
}

QStringList list_reports(const QString& folder) {
    QStringList names = QDir(folder).entryList({"stutto_report_*.json"}, QDir::Files, QDir::Name);
    std::stable_sort(names.begin(), names.end(), [](const QString& a, const QString& b) { return clock_in(a) < clock_in(b); });
    return names;
}

} // namespace

ReportFolder::ReportFolder(QObject* parent) : QObject(parent) {
    delay_.setSingleShot(true);
    delay_.setInterval(LOOK_DELAY_MS);
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, &delay_, qOverload<>(&QTimer::start));
    connect(&delay_, &QTimer::timeout, this, &ReportFolder::look);
}

void ReportFolder::start(const QString& folder) {
    if (!watcher_.directories().isEmpty()) watcher_.removePaths(watcher_.directories());
    folder_ = folder;
    attempts_.clear();
    const QStringList present = list_reports(folder);
    known_ = QSet<QString>(present.begin(), present.end());
    watcher_.addPath(folder);
}

void ReportFolder::stop() {
    if (watcher_.directories().isEmpty()) return;
    watcher_.removePaths(watcher_.directories());
    look();
    delay_.stop();
}

void ReportFolder::look() {
    bool is_complete = true;
    for (const QString& name : list_reports(folder_)) {
        if (!known_.contains(name) && !take(name)) is_complete = false;
    }
    // The folder does not change again when a file in it is written to the end.
    if (!is_complete) delay_.start();
}

bool ReportFolder::take(const QString& name) {
    const auto text = read_small_file(folder_ + "/" + name);
    const auto entry = text ? parse_report(*text) : std::nullopt;
    if (!entry && ++attempts_[name] < MAX_ATTEMPTS) return false;
    known_.insert(name);
    attempts_.remove(name);
    if (entry) emit report_added(*entry);
    return true;
}

} // namespace stuttometer::launcher
