#pragma once

// Which programs the launcher may run, and whether it may run at all.

#include <QString>
#include <QStringList>

#include <sys/types.h>

namespace stuttometer::launcher {

// Starts a program as root after asking the user. Only tests put another program here.
struct PrivilegedStarter {
    QString program{QStringLiteral("/usr/bin/pkexec")};
    // Without a graphical agent pkexec would ask for the password in the terminal behind the window.
    QStringList arguments{QStringLiteral("--disable-internal-agent")};
};

struct Programs {
    QString capture;  // absolute path of stuttometer, empty when it cannot be used
    PrivilegedStarter starter;
};

bool may_run_as(uid_t effective_uid) noexcept;
bool is_trusted_owner(uid_t owner, uid_t user) noexcept;

// Whether root may run this file: it is a program, and nobody but root and this user can change it, its folder or put
// another folder in the place of one above. To be asked again right before each start.
bool is_safe_for_root(const QString& program);

// The stuttometer beside the launcher, with links resolved, never one from PATH: it will run as root.
// Empty when it is missing or not safe for root.
QString find_capture_program(const QString& launcher_file);

} // namespace stuttometer::launcher
