#include "linux/anticheat/inspection.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "linux/anticheat/game_location.hpp"
#include "linux/anticheat/inspector.hpp"

namespace stuttometer::linux_port {

namespace {

constexpr size_t MAX_FOLDERS = 8;  // of one process
constexpr int MAX_ANCESTORS = 4;

// A game keeps its anti-cheat beside the folder of the program as often as inside it.
void scan_ancestors(Inspector& inspector, const std::string& prefix, fs::path folder, std::string_view home) {
    for (int i = 0; i < MAX_ANCESTORS; ++i) {
        folder = folder.parent_path();
        const std::string& name = folder.native();
        if (name.size() <= 1 || name == home || name.ends_with("/drive_c")) return;
        inspector.scan_names(prefix + name);
    }
}

// The prefix under which the folder was read, or nullopt when it is nowhere. As the process sees it first:
// inside a container the same path may be another folder. A folder that is there and cannot be read is a doubt.
std::optional<std::string> scan_game_folder(Inspector& inspector, const GameFolder& folder, uint32_t pid,
                                            std::string_view home) {
    for (const std::string& prefix : {"/proc/" + std::to_string(pid) + "/root", std::string()}) {
        const Scan scan = inspector.scan_tree(prefix + folder.path);
        if (scan == Scan::UNREADABLE) inspector.give_up("a folder of the game cannot be read");
        if (scan != Scan::DONE) continue;
        if (!folder.is_steam_root) scan_ancestors(inspector, prefix, folder.path, home);
        return prefix;
    }
    return std::nullopt;
}

std::string_view home_folder() noexcept {
    const char* const home = std::getenv("HOME");
    return home != nullptr ? home : "";
}

// The game folder as the Steam library names it, when it was moved elsewhere and linked back: its real path
// says nothing of Steam. Empty for any other folder.
std::string linked_steam_root(const std::string& folder, const fs::path& real) {
    std::error_code error;
    const fs::path named = fs::absolute(folder, error);
    std::string root = error ? std::string() : steam_game_root(named.native());
    if (root.empty()) return root;
    const fs::path target = fs::canonical(root, error);
    // A path with ".." may only pass by there.
    const bool is_inside = !error && std::mismatch(target.begin(), target.end(), real.begin(), real.end()).first == target.end();
    return is_inside ? root : std::string();
}

} // namespace

GameInspection inspect_game_folder(const std::string& folder, const InspectionLimits& limits) {
    Inspector inspector(limits);
    std::error_code error;
    const fs::path real = fs::canonical(folder, error);
    if (error || !fs::is_directory(real, error)) {
        inspector.give_up("it is not a folder that can be read");
        return inspector.finish({});
    }
    std::string root = steam_game_root(real.native());
    if (!root.empty()) inspector.add_steam_app_ids(root);
    const std::string linked = linked_steam_root(folder, real);
    if (!linked.empty() && linked != root) {
        inspector.add_steam_app_ids(linked);
        if (root.empty()) root = fs::canonical(linked, error).native();
    }
    const bool is_steam_game = !root.empty();
    if (root.empty()) root = real.native();
    if (inspector.scan_tree(root) != Scan::DONE) inspector.give_up("its folder cannot be read");
    if (!is_steam_game) scan_ancestors(inspector, {}, root, home_folder());
    return inspector.finish(std::move(root));
}

GameInspection inspect_game_process(uint32_t pid, const InspectionLimits& limits) {
    Inspector inspector(limits);
    const ProcessFacts facts = read_process_facts(pid);
    if (!facts.readable) {
        inspector.give_up("the process has ended, or belongs to another user");
        return inspector.finish({});
    }
    inspector.add_modules(facts.mapped_files);
    if (facts.steam_app_id) inspector.add_app_id(*facts.steam_app_id);

    const std::string_view home_dir = home_folder();
    std::vector<GameFolder> folders = find_game_folders(facts, home_dir);
    if (folders.size() > MAX_FOLDERS) {
        folders.resize(MAX_FOLDERS);
        inspector.give_up("the game uses more folders than can be searched");
    }
    std::string game_dir;
    for (const GameFolder& folder : folders) {
        const std::optional<std::string> prefix = scan_game_folder(inspector, folder, pid, home_dir);
        if (!prefix) continue;
        if (game_dir.empty()) game_dir = folder.path;
        // The list of games is read where the folder was: the path alone may name another place out here.
        if (folder.is_steam_root) inspector.add_steam_app_ids(*prefix + folder.path);
    }
    // A game that lies directly in the home folder: the folders beside it are not all its own, their names still count.
    if (folders.empty() && !home_dir.empty() && fs::path(facts.executable).parent_path() == fs::path(home_dir)) {
        inspector.scan_names(std::string(home_dir));
    }
    // A program of the system has no game folder. For anything else a missing folder is a doubt.
    if (game_dir.empty() && (is_windows_game(facts) || !folders.empty())) {
        inspector.give_up("the folder of the game was not found");
    }
    return inspector.finish(std::move(game_dir));
}

GameInspection inspect_loaded_modules(uint32_t pid) {
    Inspector inspector(InspectionLimits{});
    if (const auto files = read_mapped_files(pid)) {
        inspector.add_modules(*files);
    } else {
        inspector.give_up("the process has ended, or its mappings cannot be read");
    }
    return inspector.finish({});
}

std::string identify_program(uint32_t pid) {
    const std::string dir = "/proc/" + std::to_string(pid);
    std::error_code error;
    std::ifstream arguments(dir + "/cmdline", std::ios::binary);
    std::string first(4096, '\0');
    arguments.read(first.data(), static_cast<std::streamsize>(first.size()));
    first.resize(std::min(first.find('\0'), first.size()));
    return fs::read_symlink(dir + "/exe", error).string() + "\n" + first;
}

std::string describe_inspection(const GameInspection& inspection) {
    if (inspection.verdict == AntiCheatVerdict::NONE_RECOGNIZED) {
        return "No known anti-cheat was recognized. The list is incomplete: this does not mean that the game has none.";
    }
    if (inspection.verdict == AntiCheatVerdict::UNDETERMINED) {
        return "It could not be checked for an anti-cheat: " + inspection.reason + ".";
    }
    std::string text = "Anti-cheat found: ";
    for (const AntiCheatFinding& item : inspection.findings) {
        if (&item != &inspection.findings.front()) text += "; ";
        text += item.name;
        switch (item.kind) {
            case EvidenceKind::FILE: text += " (in the game folder: "; break;
            case EvidenceKind::MODULE: text += " (loaded in the game: "; break;
            case EvidenceKind::STEAM_APP_ID: text += " (known for Steam AppID "; break;
        }
        text += item.evidence + ")";
    }
    return text + ".";
}

} // namespace stuttometer::linux_port
