#include "linux/launcher/steam_library.hpp"

#include <algorithm>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include "linux/launcher/files.hpp"
#include "linux/launcher/vdf.hpp"

namespace stuttometer::launcher {

namespace {

constexpr qsizetype MAX_LIBRARIES = 64;
constexpr int MAX_MANIFESTS = 5000;
constexpr uint32_t SHARED_REDISTRIBUTABLES = 228980;
constexpr uint32_t STATE_FULLY_INSTALLED = 4;

std::optional<VdfDocument> read_vdf(const QString& path) {
    const auto text = read_small_file(path);
    return text ? parse_vdf(*text) : std::nullopt;
}

void add_folder(QStringList& list, const QString& path) {
    if (!QDir::isAbsolutePath(path) || list.size() >= MAX_LIBRARIES) return;
    const QString real = QFileInfo(path).canonicalFilePath();
    if (!real.isEmpty() && QFileInfo(real + "/steamapps").isDir() && !list.contains(real)) list += real;
}

QString text_value(const VdfDocument& document, int section, std::string_view key) {
    return QString::fromStdString(document.find_value(section, key).value_or(""));
}

// Proton and the runtimes carry a file that tells Steam how to run other programs with them.
bool is_steam_tool(uint32_t app_id, const QString& folder) {
    return app_id == SHARED_REDISTRIBUTABLES || QFileInfo::exists(folder + "/toolmanifest.vdf");
}

std::optional<SteamGame> read_manifest(const QString& path, const QString& common) {
    const auto document = read_vdf(path);
    const auto section = document ? document->find_section(-1, "AppState") : std::nullopt;
    if (!section) return std::nullopt;
    const QString folder_name = text_value(*document, *section, "installdir");
    // One name below "common", and nothing that leads out of it.
    if (folder_name.isEmpty() || folder_name.contains('/') || folder_name == "." || folder_name == "..") return std::nullopt;

    SteamGame game;
    game.app_id = text_value(*document, *section, "appid").toUInt();
    game.name = clean_line(text_value(*document, *section, "name"), 120);
    game.folder = common + "/" + folder_name;
    const uint32_t state = text_value(*document, *section, "StateFlags").toUInt();
    if (game.app_id == 0 || (state & STATE_FULLY_INSTALLED) == 0) return std::nullopt;
    if (!QFileInfo(game.folder).isDir() || is_steam_tool(game.app_id, game.folder)) return std::nullopt;
    if (game.name.isEmpty()) game.name = clean_line(folder_name, 120);
    return game;
}

} // namespace

QStringList find_steam_roots(const QString& home) {
    QStringList roots;
    for (const char* place : {"/.local/share/Steam", "/.steam/steam", "/.steam/root", "/.steam/debian-installation",
                              "/.var/app/com.valvesoftware.Steam/.local/share/Steam", "/snap/steam/common/.local/share/Steam"}) {
        add_folder(roots, home + QLatin1String(place));
    }
    return roots;
}

QStringList find_libraries(const QString& steam_root) {
    QStringList libraries;
    add_folder(libraries, steam_root);
    const auto document = read_vdf(steam_root + "/steamapps/libraryfolders.vdf");
    const auto section = document ? document->find_section(-1, "libraryfolders") : std::nullopt;
    if (!section) return libraries;
    const auto& entries = document->entries();
    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].parent != *section) continue;
        // Old clients wrote the path itself where new ones write a section.
        add_folder(libraries, entries[i].is_section ? text_value(*document, static_cast<int>(i), "path")
                                                    : QString::fromStdString(entries[i].value));
    }
    return libraries;
}

std::vector<SteamGame> find_installed_games(const QStringList& steam_roots) {
    QStringList libraries;
    for (const QString& root : steam_roots) {
        for (const QString& library : find_libraries(root)) add_folder(libraries, library);
    }
    std::vector<SteamGame> games;
    int seen = 0;
    for (const QString& library : libraries) {
        QDirIterator manifests(library + "/steamapps", {"appmanifest_*.acf"}, QDir::Files);
        while (manifests.hasNext() && ++seen <= MAX_MANIFESTS) {
            if (auto game = read_manifest(manifests.next(), library + "/steamapps/common")) games.push_back(std::move(*game));
        }
    }
    std::sort(games.begin(), games.end(), [](const SteamGame& a, const SteamGame& b) {
        const int order = a.name.compare(b.name, Qt::CaseInsensitive);
        return order != 0 ? order < 0 : a.app_id < b.app_id;
    });
    return games;
}

} // namespace stuttometer::launcher
