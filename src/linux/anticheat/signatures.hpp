#pragma once

// Names of files and folders that belong to a known anti-cheat. The list can never be complete:
// "nothing recognized" does not mean that a game has no anti-cheat.

#include <cstdint>
#include <string_view>

namespace stuttometer::linux_port {

// The anti-cheat a file or folder of this name belongs to, or null. Case does not matter.
const char* match_anticheat_name(std::string_view name) noexcept;

// The same for any component of a path, separated by '/' or '\'.
const char* match_anticheat_path(std::string_view path) noexcept;

// Anti-cheats of a Steam game, separated by commas, or null when the list does not have it.
// This is the only way to see VAC, which leaves no file in the folder of the game.
const char* find_anticheat_of_steam_app(uint32_t app_id) noexcept;

} // namespace stuttometer::linux_port
