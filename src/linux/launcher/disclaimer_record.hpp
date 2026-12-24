#pragma once

// Remembers which text the user accepted. Another text has to be accepted again.

#include <QString>

namespace stuttometer::launcher {

class DisclaimerRecord {
public:
    explicit DisclaimerRecord(QString settings_file) : settings_file_(std::move(settings_file)) {}
    static QString default_file();

    bool is_accepted(const QString& program_text) const;
    bool accept(const QString& program_text) const;  // false when it could not be saved

    // Of the program's text and of the launcher's own.
    static QString fingerprint(const QString& program_text);

private:
    QString settings_file_;
};

} // namespace stuttometer::launcher
