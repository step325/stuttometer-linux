#include "linux/launcher/disclaimer_record.hpp"

#include <QCryptographicHash>
#include <QSettings>
#include <QStandardPaths>

#include "linux/launcher/strings.hpp"

namespace stuttometer::launcher {

namespace {

const QString KEY = QStringLiteral("disclaimer/accepted_sha256");

} // namespace

QString DisclaimerRecord::default_file() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/stuttometer/launcher.conf";
}

QString DisclaimerRecord::fingerprint(const QString& program_text) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const QString& text : {program_text, say(text::RISK_PROBE), say(text::RISK_CHECK), say(text::RISK_MANGOHUD)}) {
        hash.addData(text.toUtf8());
        hash.addData(QByteArrayView("\0", 1));
    }
    return QString::fromLatin1(hash.result().toHex());
}

bool DisclaimerRecord::is_accepted(const QString& program_text) const {
    if (program_text.isEmpty()) return false;
    const QSettings settings(settings_file_, QSettings::IniFormat);
    return settings.value(KEY).toString() == fingerprint(program_text);
}

bool DisclaimerRecord::accept(const QString& program_text) const {
    if (program_text.isEmpty()) return false;
    QSettings settings(settings_file_, QSettings::IniFormat);
    settings.setValue(KEY, fingerprint(program_text));
    settings.sync();
    return settings.status() == QSettings::NoError;
}

} // namespace stuttometer::launcher
