#pragma once

// Where a running game is installed, from what the kernel tells about its process.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace stuttometer::linux_port {

struct ProcessFacts {
    bool readable{false};                   // environment and mappings could be read
    std::string executable;                 // the program file; for Wine this is Wine's loader
    std::string working_dir;
    std::vector<std::string> arguments;
    std::vector<std::string> mapped_files;  // every file, code or data, without repeats in a row
    std::string install_path;               // STEAM_COMPAT_INSTALL_PATH
    std::string wine_prefix;                // WINEPREFIX, or the one of Proton
    std::optional<uint32_t> steam_app_id;
};

ProcessFacts read_process_facts(uint32_t pid);
// Mapped files only; nullopt when they cannot be read.
std::optional<std::vector<std::string>> read_mapped_files(uint32_t pid);
// Takes the variables that matter from the text of /proc/<pid>/environ.
void parse_environment(std::string_view text, ProcessFacts& facts);

struct GameFolder {
    std::string path;
    bool is_steam_root{false};  // steamapps/common/NAME: the whole game and nothing else
};

// The folders to search, best first. A folder of the system, of Wine or of a Steam tool is not one.
std::vector<GameFolder> find_game_folders(const ProcessFacts& facts, std::string_view home);
// A Windows program runs under Wine: then an unknown folder is a doubt, and not an answer.
bool is_windows_game(const ProcessFacts& facts) noexcept;

// "/x/steamapps/common/NAME" for that path or any below it; empty for others and for Steam's own tools.
std::string steam_game_root(std::string_view path);
// AppIDs in the appmanifest files next to "common" whose installdir is the folder. is_complete becomes
// false when a file or the list could not be read to the end: an AppID may then be missing.
std::vector<uint32_t> find_steam_app_ids(const std::string& steam_root, bool* is_complete = nullptr);
// One appmanifest file: its AppID when it installs into the folder of this name.
std::optional<uint32_t> parse_app_manifest(std::string_view text, std::string_view folder_name);
// A whole decimal number, 1 to 2^32-1.
std::optional<uint32_t> parse_positive_number(std::string_view text) noexcept;

} // namespace stuttometer::linux_port
