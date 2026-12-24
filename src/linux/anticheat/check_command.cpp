#include "linux/anticheat/check_command.hpp"

#include <filesystem>

#include <nlohmann/json.hpp>

#include "linux/anticheat/game_location.hpp"
#include "linux/notices.hpp"
#include "linux/platform_internal.hpp"

namespace stuttometer::linux_port {

namespace {

constexpr int JSON_SCHEMA = 1;
constexpr std::string_view GAME = "--check-game";
constexpr std::string_view PID = "--check-pid";
constexpr std::string_view DISCLAIMER = "--disclaimer";

const char* verdict_name(AntiCheatVerdict verdict) noexcept {
    switch (verdict) {
        case AntiCheatVerdict::NONE_RECOGNIZED: return "none_recognized";
        case AntiCheatVerdict::ANTI_CHEAT: return "anti_cheat";
        case AntiCheatVerdict::UNDETERMINED: break;
    }
    return "undetermined";
}

const char* kind_name(EvidenceKind kind) noexcept {
    switch (kind) {
        case EvidenceKind::FILE: return "file";
        case EvidenceKind::MODULE: return "module";
        case EvidenceKind::STEAM_APP_ID: break;
    }
    return "steam_app_id";
}

int exit_code(const GameInspection& inspection) noexcept {
    switch (inspection.verdict) {
        case AntiCheatVerdict::NONE_RECOGNIZED: return 0;
        case AntiCheatVerdict::ANTI_CHEAT: return EXIT_ANTI_CHEAT;
        case AntiCheatVerdict::UNDETERMINED: break;
    }
    return EXIT_UNDETERMINED;
}

int usage_error(std::ostream& err, std::string_view text) {
    err << "error: [STUTTOMETER] " << text << "\n";
    return 2;
}

} // namespace

std::string inspection_as_json(const GameInspection& inspection) {
    nlohmann::ordered_json json;
    json["schema"] = JSON_SCHEMA;
    json["verdict"] = verdict_name(inspection.verdict);
    json["probe_allowed"] = inspection.allows_probes();
    json["findings"] = nlohmann::ordered_json::array();
    for (const AntiCheatFinding& item : inspection.findings) {
        json["findings"].push_back({{"name", item.name},
                                    {"kind", kind_name(item.kind)},
                                    {"evidence", linux_impl::sanitize_utf8(item.evidence)}});
    }
    json["steam_app_id"] = inspection.steam_app_id ? nlohmann::ordered_json(*inspection.steam_app_id) : nullptr;
    json["game_dir"] = inspection.game_dir.empty() ? nlohmann::ordered_json(nullptr)
                                                   : nlohmann::ordered_json(linux_impl::sanitize_utf8(inspection.game_dir));
    json["message"] = linux_impl::sanitize_utf8(describe_inspection(inspection));
    return json.dump(2);
}

bool is_check_command(std::string_view argument) noexcept {
    return argument == GAME || argument == PID || argument == DISCLAIMER;
}

std::optional<int> run_check_command(int argc, const char* const* argv, std::ostream& out, std::ostream& err) {
    if (argc < 2 || !is_check_command(argv[1])) return std::nullopt;
    const std::string_view command = argv[1];
    if (command == DISCLAIMER) {
        if (argc != 2) return usage_error(err, "--disclaimer takes no other option");
        out << disclaimer_text();
        return 0;
    }
    if (argc != 3) return usage_error(err, std::string(command) + " takes one value and no other option");
    GameInspection inspection;
    if (command == GAME) {
        std::error_code error;
        if (!std::filesystem::is_directory(argv[2], error)) return usage_error(err, "--check-game needs an existing folder");
        inspection = inspect_game_folder(argv[2]);
    } else {
        const auto pid = parse_positive_number(argv[2]);
        if (!pid || *pid > INT32_MAX) return usage_error(err, "--check-pid needs a process id");
        inspection = inspect_game_process(*pid);
    }
    out << inspection_as_json(inspection) << "\n";
    return exit_code(inspection);
}

} // namespace stuttometer::linux_port
