#include "linux/launcher/programs.hpp"

#include <QFile>
#include <QFileInfo>

#include <sys/stat.h>
#include <unistd.h>

namespace stuttometer::launcher {

namespace {

// Nobody else can put another file or other content in its place.
bool is_trusted(const QString& path, mode_t type) {
    struct stat info {};
    if (::lstat(QFile::encodeName(path).constData(), &info) != 0) return false;
    return (info.st_mode & S_IFMT) == type && (info.st_mode & (S_IWGRP | S_IWOTH)) == 0 && is_trusted_owner(info.st_uid, ::getuid());
}

} // namespace

bool may_run_as(uid_t effective_uid) noexcept { return effective_uid != 0; }

bool is_trusted_owner(uid_t owner, uid_t user) noexcept { return owner == 0 || owner == user; }

QString find_capture_program(const QString& launcher_file) {
    const QString launcher = QFileInfo(launcher_file).canonicalFilePath();
    if (launcher.isEmpty()) return {};
    const QString folder = QFileInfo(launcher).path();
    const QString program = folder + "/stuttometer";  // a link in its place is refused as well
    const bool is_safe = is_trusted(folder, S_IFDIR) && is_trusted(program, S_IFREG) && QFileInfo(program).isExecutable();
    return is_safe ? program : QString();
}

} // namespace stuttometer::launcher
