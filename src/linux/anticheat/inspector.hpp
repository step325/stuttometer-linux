#pragma once

// Collects what one inspection finds: names, AppIDs, modules, and the reason of a doubt.
// Internal to the anti-cheat check.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

#include "linux/anticheat/game_location.hpp"
#include "linux/anticheat/inspection.hpp"
#include "linux/anticheat/signatures.hpp"

namespace stuttometer::linux_port {

namespace fs = std::filesystem;

inline std::string_view last_component(std::string_view path) noexcept { return path.substr(path.find_last_of("/\\") + 1); }

// Nothing is there, which is an answer. Any other failure leaves something unseen.
inline bool is_absent(const std::error_code& error) noexcept {
    return error == std::errc::no_such_file_or_directory || error == std::errc::not_a_directory;
}

enum class Scan : uint8_t { DONE, ABSENT, UNREADABLE };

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

    // The folder with all below it. A folder inside that cannot be entered ends the search with a doubt.
    Scan scan_tree(const std::string& root) {
        std::error_code error;
        fs::recursive_directory_iterator item(root, error);
        if (error) return is_absent(error) ? Scan::ABSENT : Scan::UNREADABLE;
        read_app_id_file(root);
        const size_t prefix = root.size() + (root.ends_with('/') ? 0 : 1);
        for (const fs::recursive_directory_iterator end; item != end; item.increment(error)) {
            if (!may_continue()) return Scan::DONE;
            const std::string& path = item->path().native();
            add(match_anticheat_name(last_component(path)), EvidenceKind::FILE, std::string_view(path).substr(prefix));
            if (item.depth() + 1 >= limits_.max_depth && item->is_directory(error)) {
                item.disable_recursion_pending();
                give_up("its folder is nested too deeply");
            }
        }
        if (error) give_up("its folder could not be read to the end");
        return Scan::DONE;
    }

    // Only the names in a folder: what lies below may belong to other games.
    void scan_names(const std::string& folder) {
        std::error_code error;
        for (fs::directory_iterator item(folder, error), end; !error && item != end; item.increment(error)) {
            if (!may_continue()) return;
            const std::string_view name = last_component(item->path().native());
            add(match_anticheat_name(name), EvidenceKind::FILE, name);
        }
        if (error && !is_absent(error)) give_up("a folder beside the game could not be read");
    }

    void add_steam_app_ids(const std::string& steam_root) {
        bool is_complete = true;
        for (const uint32_t app_id : find_steam_app_ids(steam_root, &is_complete)) add_app_id(app_id);
        if (!is_complete) give_up("the list of Steam games beside it could not be read to the end");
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

} // namespace stuttometer::linux_port
