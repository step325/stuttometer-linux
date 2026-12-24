#pragma once

// The games Steam has installed, from its own files. Read only.

#include <cstdint>
#include <vector>

#include <QString>
#include <QStringList>

namespace stuttometer::launcher {

struct SteamGame {
    uint32_t app_id{0};
    QString name;    // cleaned for display
    QString folder;  // absolute, exists
};

// Where Steam keeps its files below this home folder: package, Flatpak and Snap.
QStringList find_steam_roots(const QString& home);
// Folders that hold a "steamapps" folder, the root itself included.
QStringList find_libraries(const QString& steam_root);
// Sorted by name, without Proton, the Steam runtimes and the shared redistributables.
std::vector<SteamGame> find_installed_games(const QStringList& steam_roots);

} // namespace stuttometer::launcher
