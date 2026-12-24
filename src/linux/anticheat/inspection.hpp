#pragma once

// Decides whether a game has an anti-cheat, from its folder or from its running process. Runs
// without root. Everything is read through the file system: nothing is written to the process, and
// it is not stopped. What cannot be checked is UNDETERMINED, which forbids probes as well.

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace stuttometer::linux_port {

enum class AntiCheatVerdict : uint8_t { NONE_RECOGNIZED, ANTI_CHEAT, UNDETERMINED };

enum class EvidenceKind : uint8_t { FILE, MODULE, STEAM_APP_ID };

struct AntiCheatFinding {
    std::string name;      // "BattlEye"
    EvidenceKind kind{EvidenceKind::FILE};
    std::string evidence;  // path below the game folder, module name, or Steam AppID
};

struct GameInspection {
    AntiCheatVerdict verdict{AntiCheatVerdict::UNDETERMINED};
    std::vector<AntiCheatFinding> findings{};  // at most one for each anti-cheat and kind
    std::string reason{};                      // why it is undetermined
    std::string game_dir{};                    // empty when unknown
    std::optional<uint32_t> steam_app_id{};

    bool allows_probes() const noexcept { return verdict == AntiCheatVerdict::NONE_RECOGNIZED; }
};

struct InspectionLimits {
    size_t max_entries{500'000};  // files and folders of one game
    int max_depth{24};
    const std::atomic<bool>* cancel{nullptr};
};

GameInspection inspect_game_folder(const std::string& folder, const InspectionLimits& limits = {});
GameInspection inspect_game_process(uint32_t pid, const InspectionLimits& limits = {});

// Only the files the process has mapped: cheap enough to repeat while it runs. A process whose
// mappings cannot be read is UNDETERMINED.
GameInspection inspect_loaded_modules(uint32_t pid);

// Program file and first argument: another value means that the process has become another program.
std::string identify_program(uint32_t pid);

// One sentence: what was found and where, or why it could not be checked.
std::string describe_inspection(const GameInspection& inspection);

} // namespace stuttometer::linux_port
