// What the anti-cheat check reads about a game (src/linux/anticheat): the environment and the paths of the
// process, and Steam's manifests. The input serves as each of them.
#include "fuzz_common.hpp"
#include "linux/anticheat/check_command.hpp"
#include "linux/anticheat/game_location.hpp"
#include "linux/anticheat/signatures.hpp"

using namespace stuttometer::linux_port;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    const std::string_view text = stt_fuzz::as_text(data, size);
    (void)match_anticheat_path(text);
    (void)parse_app_manifest(text, "Game");

    ProcessFacts facts;
    parse_environment(text, facts);
    FUZZ_CHECK(!facts.steam_app_id || *facts.steam_app_id != 0);
    std::string_view lines = text;
    facts.executable = stt_fuzz::take_until(lines, '\n');
    facts.working_dir = stt_fuzz::take_until(lines, '\n');
    facts.arguments.emplace_back(stt_fuzz::take_until(lines, '\n'));
    while (!lines.empty()) facts.mapped_files.emplace_back(stt_fuzz::take_until(lines, '\n'));
    for (const GameFolder& folder : find_game_folders(facts, "/home/p")) {
        FUZZ_CHECK(folder.path.starts_with('/') && folder.path != "/" && folder.path != "/home/p");
        FUZZ_CHECK(!folder.is_steam_root || steam_game_root(folder.path) == folder.path);
    }

    GameInspection inspection;
    inspection.game_dir = inspection.reason = text;
    inspection.findings.push_back({"x", EvidenceKind::FILE, std::string(text)});
    FUZZ_CHECK(nlohmann::json::parse(inspection_as_json(inspection))["probe_allowed"] == false);
    return 0;
}
