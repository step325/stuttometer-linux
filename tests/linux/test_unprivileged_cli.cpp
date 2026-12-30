// Linux counterpart of test_cli_non_admin_does_not_truncate_or_create_dirs (C4-10) in
// tests/test_cli_args.cpp. That one builds a restricted Windows token, which has no
// equivalent here: running the binary as a normal user is already the same case.

#include "test_common.hpp"

#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

constexpr int SKIPPED = 77;

std::string slurp(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Runs the command line tool with its output in `log`; returns the exit code, -1 on a hang.
int run_cli(std::vector<std::string> args, const fs::path& log) {
    args.insert(args.begin(), STT_CLI_PATH);
    std::vector<char*> argv;
    for (std::string& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&actions, 1, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawn_file_actions_adddup2(&actions, 1, 2);
    pid_t pid = -1;
    const int rc = posix_spawn(&pid, STT_CLI_PATH, &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    STUTTO_ASSERT(rc == 0);

    int status = 0;
    for (int i = 0; i < 1500; ++i) {
        if (waitpid(pid, &status, WNOHANG) == pid) return WIFEXITED(status) ? WEXITSTATUS(status) : -2;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    kill(pid, SIGKILL);
    waitpid(pid, &status, 0);
    return -1;
}

void test_capture_leaves_no_trace(const fs::path& dir) {
    std::cout << "[TEST] A capture without privileges creates and truncates nothing...\n";
    const fs::path sentinel = dir / "keep_me.ndjson";
    std::ofstream(sentinel, std::ios::binary) << "KEEP_ME";
    const fs::path reports = dir / "should_not_be_created";
    const fs::path log = dir / "cli.log";

    STUTTO_ASSERT(run_cli({"--output-dir", reports.string(), "--dump-events", sentinel.string()}, log) == 1);
    STUTTO_ASSERT(!fs::exists(reports));
    STUTTO_ASSERT(slurp(sentinel) == "KEEP_ME");
    STUTTO_ASSERT(slurp(log).find("root") != std::string::npos);  // it says how to start it
}

void test_harmless_options_work(const fs::path& dir) {
    std::cout << "[TEST] Options that capture nothing need no privileges...\n";
    for (const char* option : {"--version", "--help", "--dump-effective-config"}) {
        STUTTO_ASSERT(run_cli({option}, dir / "cli.log") == 0);
        STUTTO_ASSERT(!slurp(dir / "cli.log").empty());
    }
    // The version of the original, then the number of the release of this fork.
    STUTTO_ASSERT(run_cli({"--version"}, dir / "cli.log") == 0);
    const std::string number = slurp(STT_RELEASE_NUMBER);
    STUTTO_ASSERT_MSG(slurp(dir / "cli.log") == "Stuttometer v" STT_ORIGINAL_VERSION "-linux." + number, slurp(dir / "cli.log"));
}

void test_help_describes_this_platform(const fs::path& dir) {
    std::cout << "[TEST] --help and warnings speak about Linux...\n";
    const fs::path log = dir / "cli.log";
    STUTTO_ASSERT(run_cli({"--help"}, log) == 0);
    const std::string help = slurp(log);
    std::ifstream words(STT_WORD_LIST);
    size_t count = 0;
    for (std::string word; std::getline(words, word); ++count) {
        STUTTO_ASSERT_MSG(help.find(word) == std::string::npos, word);
    }
    STUTTO_ASSERT(count > 20);
    for (const char* option : {"--run-as USER", "--refresh-hz", "--frame-source probe|kernel|mangohud", "--check-game DIR",
                               "--check-pid PID", "--disclaimer", "eBPF", "No effect: GPU memory eviction"}) {
        STUTTO_ASSERT_MSG(help.find(option) != std::string::npos, option);
    }

    STUTTO_ASSERT(run_cli({"--dump-effective-config", "--vram-threshold-mb", "9"}, log) == 0);
    STUTTO_ASSERT(slurp(log).find("--vram-threshold-mb has no effect") != std::string::npos);
    STUTTO_ASSERT(run_cli({"--dump-effective-config"}, log) == 0);
    STUTTO_ASSERT(slurp(log).find("no effect") == std::string::npos);
    for (const char* rate : {"nan", "-nan", "inf", "-inf", "0", "-60", "5", "1e9", "1e999", "60x", ""}) {
        STUTTO_ASSERT_MSG(run_cli({"--dump-effective-config", "--refresh-hz", rate}, log) == 2, rate);
        STUTTO_ASSERT_MSG(slurp(log).find("--refresh-hz") != std::string::npos, slurp(log));
    }
    STUTTO_ASSERT(run_cli({"--dump-effective-config", "--refresh-hz", "143.99"}, log) == 0);
}

// What a launcher relies on: exit codes, and JSON alone on standard output.
void test_anticheat_commands(const fs::path& dir) {
    std::cout << "[TEST] --check-game, --check-pid, --disclaimer and --frame-source...\n";
    const fs::path log = dir / "cli.log";
    fs::create_directories(dir / "game/BattlEye");
    fs::create_directories(dir / "clean");
    STUTTO_ASSERT(run_cli({"--check-game", (dir / "game").string()}, log) == 4);
    const std::string found = slurp(log);
    STUTTO_ASSERT_MSG(found.starts_with("{") && found.ends_with("}\n"), found);
    for (const char* part : {R"("schema": 1)", R"("verdict": "anti_cheat")", R"("probe_allowed": false)", R"("name": "BattlEye")",
                             R"("kind": "file")", R"("evidence": "BattlEye")", R"("steam_app_id": null)", R"("message": )"}) {
        STUTTO_ASSERT_MSG(found.find(part) != std::string::npos, part + found);
    }
    STUTTO_ASSERT(run_cli({"--check-game", (dir / "clean").string()}, log) == 0);
    STUTTO_ASSERT(slurp(log).find(R"("verdict": "none_recognized")") != std::string::npos);
    STUTTO_ASSERT(run_cli({"--check-pid", std::to_string(getpid())}, log) == 0);
    STUTTO_ASSERT(run_cli({"--check-pid", "1"}, log) == 5);
    STUTTO_ASSERT(slurp(log).find(R"("verdict": "undetermined")") != std::string::npos);
    STUTTO_ASSERT(run_cli({"--disclaimer"}, log) == 0);
    STUTTO_ASSERT(slurp(log).find("without warranty") != std::string::npos);
    const std::vector<std::vector<std::string>> mistakes{
        {"--check-game"}, {"--check-game", (dir / "missing").string()}, {"--check-game", "/", "--redact"}, {"--check-pid", "x"},
        {"--check-pid", "0"}, {"--redact", "--check-pid", "1"}, {"--redact", "--disclaimer"}, {"--frame-source", "none"}};
    for (const auto& arguments : mistakes) STUTTO_ASSERT_MSG(run_cli(arguments, log) == 2, arguments[0] + slurp(log));
    STUTTO_ASSERT(run_cli({"--frame-source", "mangohud", "--dump-effective-config"}, log) == 0);
}

// Error messages end up in bug reports, so --redact covers them too, whatever the order of the options.
void test_redacted_errors(const fs::path& dir) {
    std::cout << "[TEST] --redact hides paths in error messages...\n";
    const fs::path log = dir / "cli.log";
    const std::string missing = "/home/some.body/private notes/config.json";
    STUTTO_ASSERT(run_cli({"--config", missing, "--dump-effective-config"}, log) == 2);
    STUTTO_ASSERT_MSG(slurp(log).find(missing) != std::string::npos, slurp(log));  // the case is a real one
    STUTTO_ASSERT(run_cli({"--config", missing, "--dump-effective-config", "--redact"}, log) == 2);
    const std::string text = slurp(log);
    for (const char* part : {"some.body", "private", "notes"}) STUTTO_ASSERT_MSG(text.find(part) == std::string::npos, text);
    STUTTO_ASSERT_MSG(text.find("config") != std::string::npos && text.ends_with('\n'), text);
}

// A config file may come from someone else: whatever it holds, the answer is a usage error.
void test_hostile_config_files(const fs::path& dir) {
    std::cout << "[TEST] Broken, endless and disguised config files...\n";
    const fs::path log = dir / "cli.log";
    const auto run_with = [&](const fs::path& config) {
        return run_cli({"--dump-effective-config", "--config", config.string()}, log);
    };
    std::ofstream(dir / "number.json") << R"({"window_pre_ms": 1e999})";
    STUTTO_ASSERT(run_with(dir / "number.json") == 2);

    STUTTO_ASSERT(mkfifo((dir / "fifo.json").c_str(), 0600) == 0);
    STUTTO_ASSERT(run_with(dir / "fifo.json") == 2);
    STUTTO_ASSERT(run_with("/dev/zero") == 2);

    std::ofstream(dir / "large.json") << "{\"a\": \"" << std::string(2 << 20, 'x') << "\"}";
    STUTTO_ASSERT(run_with(dir / "large.json") == 2);

    std::ofstream(dir / "escape.json") << R"({"provider_tier": "\u001b[2J\u009b1m\u0007full"})";
    STUTTO_ASSERT(run_with(dir / "escape.json") == 2);
    const std::string text = slurp(log);
    STUTTO_ASSERT(text.find("Invalid provider tier") != std::string::npos);
    STUTTO_ASSERT(text.find_first_of("\x1b\x07") == std::string::npos && text.find("\xc2\x9b") == std::string::npos);
}

void test_paths_keep_their_bytes(const fs::path& dir) {
    std::cout << "[TEST] A file name that is not UTF-8 is used as it is...\n";
    const fs::path config = dir / "b\xff.json";
    std::ofstream(config) << R"({"cooldown_ms": 2345})";
    STUTTO_ASSERT(run_cli({"--dump-effective-config", "--config", config.string()}, dir / "cli.log") == 0);
    STUTTO_ASSERT(slurp(dir / "cli.log").find("2345") != std::string::npos);
}

}  // namespace

int main() {
    if (geteuid() == 0) {
        std::cout << "Skipped: this test is about running as a normal user.\n";
        return SKIPPED;
    }
    const fs::path dir = fs::temp_directory_path() / ("stutto_unprivileged_" + std::to_string(getpid()));
    fs::create_directories(dir);
    int rc = 0;
    try {
        test_capture_leaves_no_trace(dir);
        test_harmless_options_work(dir);
        test_help_describes_this_platform(dir);
        test_anticheat_commands(dir);
        test_redacted_errors(dir);
        test_hostile_config_files(dir);
        test_paths_keep_their_bytes(dir);
        std::cout << "All tests PASSED.\n";
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        rc = 1;
    }
    fs::remove_all(dir);
    return rc;
}
