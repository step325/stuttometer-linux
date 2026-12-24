#include "linux/launcher/files.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <sys/stat.h>

#include "linux/config_file.hpp"

namespace stuttometer::launcher {

std::optional<std::string> read_small_file(const QString& path) {
    std::string error;
    return linux_port::read_config_file(QFile::encodeName(path).toStdString(), error);
}

QString clean_line(const QString& text, qsizetype max_length) {
    QString clean;
    for (const QChar c : text) {
        if (clean.size() >= max_length) {
            if (clean.back().isHighSurrogate()) clean.chop(1);
            return clean + QStringLiteral("...");
        }
        const bool is_hidden = c.category() == QChar::Other_Control || c.category() == QChar::Other_Format ||
                               c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph;
        clean += is_hidden ? QChar(u' ') : c;
    }
    return clean.trimmed();
}

bool create_private_folder(const QString& path) {
    const QFileInfo folder(path);
    if (!folder.isAbsolute()) return false;
    if (folder.exists()) return folder.isDir() && folder.isWritable();
    if (!QDir().mkpath(folder.absolutePath())) return false;
    return ::mkdir(QFile::encodeName(QDir::cleanPath(path)).constData(), 0700) == 0;
}

} // namespace stuttometer::launcher
