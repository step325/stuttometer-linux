#pragma once

// Follows the folder of the reports during a capture.

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>

#include "linux/launcher/report_file.hpp"

namespace stuttometer::launcher {

class ReportFolder : public QObject {
    Q_OBJECT

public:
    explicit ReportFolder(QObject* parent = nullptr);

    void start(const QString& folder);  // reports that are already there do not count
    void stop();                        // after a last look
    const QString& folder() const noexcept { return folder_; }

signals:
    void report_added(const stuttometer::launcher::ReportEntry& entry);

private:
    void look();
    bool take(const QString& name);  // false: try again later

    QString folder_;
    QSet<QString> known_;
    QHash<QString, int> attempts_;
    QFileSystemWatcher watcher_;
    QTimer delay_;
};

} // namespace stuttometer::launcher
