#pragma once

// The few values of a report that the window shows.

#include <optional>
#include <string_view>

#include <QDateTime>
#include <QString>

namespace stuttometer::launcher {

struct ReportEntry {
    QDateTime time;         // UTC; invalid when the report does not say it
    double duration_ms{0};  // of the late frame; 0 for sound dropouts
    double usual_ms{0};     // of the frames before it; 0 when the report does not say it
    QString cause;          // identifier of the cause ranked first, empty when there is none
};

// nullopt when it is not a report, or not a whole one yet.
std::optional<ReportEntry> parse_report(std::string_view json);

QString cause_label(const QString& cause);

} // namespace stuttometer::launcher
