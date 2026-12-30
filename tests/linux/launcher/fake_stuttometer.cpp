// Stands in for stuttometer in the launcher tests: same options, codes and messages, no capture.
// FAKE_LOG: file that receives the arguments of a capture, one on each line.
// FAKE_LINES: more messages of a capture, one each line.
// FAKE_CAPTURE: "exit N" ends the capture at once with that code, "deaf" ignores SIGINT.

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#include <unistd.h>

namespace {

volatile std::sig_atomic_t g_stop = 0;

std::string variable(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? value : "";
}

// The game folder says what to answer, in the file "fake_verdict".
int answer_check(const std::string& folder) {
    std::ifstream file(folder + "/fake_verdict");
    std::string wanted;
    file >> wanted;
    if (wanted == "hang") pause();
    if (wanted == "slow") {  // no anti-cheat, but late
        usleep(100'000);
        wanted = "none";
    }
    if (wanted == "garbage") {
        std::puts("{ \"schema\": 1, \"probe_allowed\": tr");
        return 0;
    }
    const bool has_anticheat = wanted == "anti_cheat";
    const bool is_clean = wanted == "none";
    std::printf(R"({"schema":1,"verdict":"%s","probe_allowed":%s,"findings":[%s],"game_dir":"%s","message":"%s"})",
                has_anticheat ? "anti_cheat" : is_clean ? "none_recognized" : "undetermined", is_clean ? "true" : "false",
                has_anticheat ? R"({"name":"BattlEye","kind":"file","evidence":"BattlEye/BEService.exe"})" : "", folder.c_str(),
                has_anticheat ? "Anti-cheat found: BattlEye (in the game folder: BattlEye/BEService.exe)."
                : is_clean    ? "No known anti-cheat was recognized. The list is incomplete: this does not mean that the game has none."
                              : "It could not be checked for an anti-cheat: its folder cannot be read.");
    return has_anticheat ? 4 : is_clean ? 0 : 5;
}

int capture(int argc, char** argv) {
    std::ofstream log(variable("FAKE_LOG"));
    for (int i = 0; i < argc; ++i) log << argv[i] << '\n';
    log.close();
    const std::string mode = variable("FAKE_CAPTURE");
    std::signal(SIGINT, mode == "deaf" ? SIG_IGN : +[](int) { g_stop = 1; });
    // Not flushed, like the real program: it must still arrive at once.
    std::printf("info: [STUTTOMETER] Active. Monitoring frame delivery (Mode: hybrid)...\n");
    if (const std::string lines = variable("FAKE_LINES"); !lines.empty()) {
        std::fflush(stdout);
        usleep(50'000);  // they come after the start, like the real ones
        std::fputs(lines.c_str(), stdout);
        std::fflush(stdout);
    }
    if (mode.rfind("exit ", 0) == 0) return std::atoi(mode.c_str() + 5);
    while (g_stop == 0) usleep(5'000);
    std::printf("info: [STUTTOMETER] Done. Total reports generated: 0\n");
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const std::string first = argc > 1 ? argv[1] : "";
    if (first == "--disclaimer") {
        const std::string text = variable("FAKE_DISCLAIMER");
        if (text == "none") return 1;
        std::puts(text.empty() ? "DISCLAIMER: as is." : text.c_str());
        return 0;
    }
    if ((first == "--check-game" || first == "--check-pid") && argc == 3) return answer_check(argv[2]);
    return capture(argc, argv);
}
