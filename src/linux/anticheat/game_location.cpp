#include "linux/anticheat/game_location.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>

namespace stuttometer::linux_port {

namespace {

namespace fs = std::filesystem;

constexpr size_t MAX_MANIFEST_BYTES = 256 * 1024;
constexpr size_t MAX_MANIFESTS = 10'000;

char lower(char c) noexcept { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; }

std::string to_lower(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(), lower);
    return result;
}

std::string_view file_name(std::string_view path) noexcept { return path.substr(path.find_last_of("/\\") + 1); }
std::string_view parent(std::string_view path) noexcept { return path.substr(0, path.find_last_of('/')); }

bool is_windows_program(std::string_view path) { return to_lower(path).ends_with(".exe"); }

// Folders that hold programs of the system, or of Wine, and no game.
bool is_system_folder(std::string_view path) {
    constexpr std::array<std::string_view, 9> ROOTS{"/usr/", "/bin/", "/sbin/", "/lib/", "/lib64/", "/etc/", "/proc/",
                                                    "/dev/", "/run/host/"};
    const std::string text = std::string(path) + "/";
    if (text.find("/drive_c/windows/") != std::string::npos) return true;
    return std::any_of(ROOTS.begin(), ROOTS.end(), [&](std::string_view root) { return text.starts_with(root); });
}

// "S:\common\Game\x.exe" as the prefix maps it; Z: is the root of the file system.
std::string unix_path(std::string_view path, std::string_view wine_prefix) {
    if (path.starts_with('/')) return std::string(path);
    if (path.size() < 3 || path[1] != ':' || (path[2] != '\\' && path[2] != '/')) return {};
    std::string rest(path.substr(2));
    std::replace(rest.begin(), rest.end(), '\\', '/');
    const char drive = lower(path[0]);
    if (drive == 'z') return rest;
    if (wine_prefix.empty() || drive < 'a' || drive > 'z') return {};
    return std::string(wine_prefix) + "/dosdevices/" + drive + ":" + rest;
}

class FolderList {
public:
    explicit FolderList(std::string_view home) : home_(home) {}

    void add(std::string_view folder) {
        while (folder.size() > 1 && folder.ends_with('/')) folder.remove_suffix(1);
        if (!folder.starts_with('/')) return;
        const std::string root = steam_game_root(folder);
        if (!root.empty()) return add_unique({root, true});
        if (is_steam_library(folder) || folder == "/" || folder == home_ || is_system_folder(folder)) return;
        add_unique({std::string(folder), false});
    }
    void add_steam_only(std::string_view folder) {
        if (!steam_game_root(folder).empty()) add(folder);
    }
    bool empty() const noexcept { return folders_.empty(); }
    std::vector<GameFolder> take() { return std::move(folders_); }

private:
    static bool is_steam_library(std::string_view folder) {
        return (to_lower(folder) + "/").find("/steamapps/common/") != std::string::npos;
    }
    void add_unique(GameFolder folder) {
        const bool known = std::any_of(folders_.begin(), folders_.end(),
                                       [&](const GameFolder& item) { return item.path == folder.path; });
        if (!known) folders_.push_back(std::move(folder));
    }

    std::string_view home_;
    std::vector<GameFolder> folders_;
};

// The quoted strings of one line: "key" "value".
std::pair<std::string_view, std::string_view> quoted_pair(std::string_view line) noexcept {
    std::array<std::string_view, 2> found{};
    for (std::string_view& item : found) {
        const size_t begin = line.find('"');
        if (begin == std::string_view::npos) return {};
        const size_t end = line.find('"', begin + 1);
        if (end == std::string_view::npos) return {};
        item = line.substr(begin + 1, end - begin - 1);
        line.remove_prefix(end + 1);
    }
    return {found[0], found[1]};
}

} // namespace

std::string steam_game_root(std::string_view path) {
    constexpr std::string_view MARK = "/steamapps/common/";
    const size_t at = to_lower(path).find(MARK);
    if (at == std::string::npos) return {};
    const size_t begin = at + MARK.size();
    const size_t end = std::min(path.find('/', begin), path.size());
    const std::string_view name = path.substr(begin, end - begin);
    if (name.empty() || name.starts_with("Proton") || name.starts_with("SteamLinuxRuntime")) return {};
    return std::string(path.substr(0, end));
}

bool is_windows_game(const ProcessFacts& facts) noexcept {
    return file_name(facts.executable).starts_with("wine") ||
           (!facts.arguments.empty() && is_windows_program(facts.arguments[0]));
}

std::vector<GameFolder> find_game_folders(const ProcessFacts& facts, std::string_view home) {
    FolderList folders(home);
    folders.add(facts.install_path);
    folders.add_steam_only(facts.working_dir);
    folders.add_steam_only(facts.executable);
    if (!is_windows_game(facts)) {
        folders.add(parent(facts.executable));
        return folders.take();
    }
    if (!facts.arguments.empty()) folders.add(parent(unix_path(facts.arguments[0], facts.wine_prefix)));
    for (const std::string& file : facts.mapped_files) {
        if (is_windows_program(file)) folders.add(parent(file));
    }
    if (folders.empty()) folders.add(facts.working_dir);
    return folders.take();
}

std::optional<uint32_t> parse_app_manifest(std::string_view text, std::string_view folder_name) {
    std::optional<uint32_t> app_id;
    bool installs_here = false;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        const auto [key, value] = quoted_pair(text.substr(0, end));
        if (key == "appid" && !app_id) app_id = parse_positive_number(value);
        if (key == "installdir") installs_here = to_lower(value) == to_lower(folder_name);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    }
    return installs_here ? app_id : std::nullopt;
}

std::vector<uint32_t> find_steam_app_ids(const std::string& steam_root, bool* is_complete) {
    std::vector<uint32_t> found;
    const fs::path root(steam_root);
    std::error_code error;
    size_t count = 0;
    bool is_missing_one = false;
    for (fs::directory_iterator item(root.parent_path().parent_path(), error), end; !error && item != end;
         item.increment(error)) {
        const std::string name = item->path().filename().string();
        if (!name.starts_with("appmanifest_") || !name.ends_with(".acf")) continue;
        std::error_code failed;
        if (!item->is_regular_file(failed)) continue;
        std::ifstream file(item->path(), std::ios::binary);
        if (++count > MAX_MANIFESTS || !file) {
            is_missing_one = true;
            continue;
        }
        std::string text(MAX_MANIFEST_BYTES, '\0');
        file.read(text.data(), static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<size_t>(file.gcount()));
        if (const auto app_id = parse_app_manifest(text, root.filename().string())) found.push_back(*app_id);
    }
    if (is_complete != nullptr) *is_complete = !error && !is_missing_one;
    return found;
}

} // namespace stuttometer::linux_port
