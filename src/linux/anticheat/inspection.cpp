#include "linux/anticheat/inspection.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "linux/anticheat/game_location.hpp"
#include "linux/anticheat/signatures.hpp"

namespace stuttometer::linux_port {

namespace {

namespace fs = std::filesystem;

constexpr size_t MAX_FOLDERS = 8;  // of one process
constexpr int MAX_ANCESTORS = 4;

std::string_view last_component(std::string_view path) noexcept { return path.substr(path.find_last_of("/\\") + 1); }

class Inspector {
public:
    explicit Inspector(const InspectionLimits& limits) : limits_(limits) {}

    void add(const char* name, EvidenceKind kind, std::string_view evidence) {
        if (name == nullptr) return;
        const bool known = std::any_of(result_.findings.begin(), result_.findings.end(), [&](const auto& item) {
            return item.name == name && item.kind == kind;
        });
        if (!known) result_.findings.push_back({name, kind, std::string(evidence)});
    }

    void add_app_id(uint32_t app_id) {
        if (!result_.steam_app_id) result_.steam_app_id = app_id;
        add(find_anticheat_of_steam_app(app_id), EvidenceKind::STEAM_APP_ID, std::to_string(app_id));
    }

    void add_modules(const std::vector<std::string>& files) {
        for (const std::string& file : files) {
            add(match_anticheat_path(file), EvidenceKind::MODULE, last_component(file));
        }
    }

    void give_up(std::string reason) {
        if (result_.reason.empty()) result_.reason = std::move(reason);
    }

    // The folder with all below it. False when it cannot be opened.
    bool scan_tree(const std::string& root) {
        std::error_code error;
        fs::recursive_directory_iterator item(root, fs::directory_options::skip_permission_denied, error);
        if (error) return false;
        read_app_id_file(root);
        const size_t prefix = root.size() + (root.ends_with('/') ? 0 : 1);
        for (const fs::recursive_directory_iterator end; item != end; item.increment(error)) {
            if (!may_continue()) return true;
            const std::string& path = item->path().native();
            add(match_anticheat_name(last_component(path)), EvidenceKind::FILE, std::string_view(path).substr(prefix));
            if (item.depth() + 1 >= limits_.max_depth && item->is_directory(error)) {
                item.disable_recursion_pending();
                give_up("its folder is nested too deeply");
            }
        }
        if (error) give_up("its folder could not be read to the end");
        return true;
    }

    // Only the names in a folder: what lies below may belong to other games.
    void scan_names(const std::string& folder) {
        std::error_code error;
        for (fs::directory_iterator item(folder, error), end; !error && item != end; item.increment(error)) {
            if (!may_continue()) return;
            const std::string_view name = last_component(item->path().native());
            add(match_anticheat_name(name), EvidenceKind::FILE, name);
        }
    }

    GameInspection finish(std::string game_dir) {
        result_.game_dir = std::move(game_dir);
        result_.verdict = !result_.findings.empty()  ? AntiCheatVerdict::ANTI_CHEAT
                          : !result_.reason.empty() ? AntiCheatVerdict::UNDETERMINED
                                                    : AntiCheatVerdict::NONE_RECOGNIZED;
        if (result_.verdict != AntiCheatVerdict::UNDETERMINED) result_.reason.clear();
        return std::move(result_);
    }

private:
    bool may_continue() {
        if (limits_.cancel != nullptr && limits_.cancel->load(std::memory_order_relaxed)) {
            give_up("the check was interrupted");
        } else if (++entries_ > limits_.max_entries) {
            give_up("its folder holds too many files");
        } else {
            return true;
        }
        return false;
    }

    void read_app_id_file(const std::string& folder) {
        std::error_code error;
        const fs::path path = fs::path(folder) / "steam_appid.txt";
        if (!fs::is_regular_file(path, error)) return;
        std::ifstream file(path);
        std::string digits(16, '\0');
        file.read(digits.data(), static_cast<std::streamsize>(digits.size()));
        digits.resize(static_cast<size_t>(file.gcount()));
        digits.resize(std::min(digits.find_first_not_of("0123456789"), digits.size()));
        if (const auto app_id = parse_positive_number(digits)) add_app_id(*app_id);
    }

    const InspectionLimits limits_;
    GameInspection result_;
    size_t entries_{0};
};

// A game keeps its anti-cheat beside the folder of the program as often as inside it.
void scan_ancestors(Inspector& inspector, const std::string& prefix, fs::path folder, std::string_view home) {
    for (int i = 0; i < MAX_ANCESTORS; ++i) {
        folder = folder.parent_path();
        const std::string& name = folder.native();
        if (name.size() <= 1 || name == home || name.ends_with("/drive_c")) return;
        inspector.scan_names(prefix + name);
    }
}

bool scan_game_folder(Inspector& inspector, const GameFolder& folder, uint32_t pid, std::string_view home) {
    // As the process sees it first: inside a container the same path may be another folder.
    for (const std::string& prefix : {"/proc/" + std::to_string(pid) + "/root", std::string()}) {
        if (!inspector.scan_tree(prefix + folder.path)) continue;
        if (!folder.is_steam_root) scan_ancestors(inspector, prefix, folder.path, home);
        return true;
    }
    return false;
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
    if (root.empty()) {
        root = real.native();
    } else {
        for (const uint32_t app_id : find_steam_app_ids(root)) inspector.add_app_id(app_id);
    }
    if (!inspector.scan_tree(root)) inspector.give_up("its folder cannot be read");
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

    const char* const home = std::getenv("HOME");
    const std::string_view home_dir = home != nullptr ? home : "";
    std::vector<GameFolder> folders = find_game_folders(facts, home_dir);
    if (folders.size() > MAX_FOLDERS) folders.resize(MAX_FOLDERS);
    std::string game_dir;
    for (const GameFolder& folder : folders) {
        if (!scan_game_folder(inspector, folder, pid, home_dir)) continue;
        if (game_dir.empty()) game_dir = folder.path;
        if (!folder.is_steam_root) continue;
        for (const uint32_t app_id : find_steam_app_ids(folder.path)) inspector.add_app_id(app_id);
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
