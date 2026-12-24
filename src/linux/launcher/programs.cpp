#include "linux/launcher/programs.hpp"

#include <optional>

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <sys/stat.h>
#include <unistd.h>

namespace stuttometer::launcher {

namespace {

// Nobody else can change it. In a folder "change" means: add, rename or remove what is in it.
bool is_only_ours(const struct stat& info) {
    return is_trusted_owner(info.st_uid, ::getuid()) && (info.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}

// In a folder with the sticky bit, such as /tmp, only the owner can rename or remove an entry. The entry on
// our way has already been found to belong to root or to this user.
bool protects_its_entries(const struct stat& info) {
    return is_only_ours(info) || (is_trusted_owner(info.st_uid, ::getuid()) && (info.st_mode & S_ISVTX) != 0);
}

std::optional<struct stat> look_at(const QString& path, mode_t type) {
    struct stat info {};
    if (::lstat(QFile::encodeName(path).constData(), &info) != 0 || (info.st_mode & S_IFMT) != type) return std::nullopt;
    return info;
}

} // namespace

bool may_run_as(uid_t effective_uid) noexcept { return effective_uid != 0; }

bool is_trusted_owner(uid_t owner, uid_t user) noexcept { return owner == 0 || owner == user; }

bool is_safe_for_root(const QString& program) {
    if (!program.startsWith('/') || QDir::cleanPath(program) != program) return false;
    const auto file = look_at(program, S_IFREG);  // a link in its place is refused as well
    if (!file || !is_only_ours(*file) || !QFileInfo(program).isExecutable()) return false;
    QString folder = QFileInfo(program).path();
    // Not even with the sticky bit: another user could add the helper that the program starts from here.
    const auto nearest = look_at(folder, S_IFDIR);
    if (!nearest || !is_only_ours(*nearest)) return false;
    while (folder != "/") {
        folder = QFileInfo(folder).path();
        const auto info = look_at(folder, S_IFDIR);
        if (!info || !protects_its_entries(*info)) return false;
    }
    return true;
}

QString find_capture_program(const QString& launcher_file) {
    const QString launcher = QFileInfo(launcher_file).canonicalFilePath();
    if (launcher.isEmpty()) return {};
    const QString program = QFileInfo(launcher).path() + "/stuttometer";
    return is_safe_for_root(program) ? program : QString();
}

} // namespace stuttometer::launcher
