// Parsing and decision logic of the privilege drop. The real drop needs root and is
// covered by tests/linux/vm/capture. Nearest test: test_platform_linux (capabilities),
// which must stay independent of the capture backend.
#include "test_common.hpp"
#include "linux/privileges.hpp"

#include <array>
#include <cstdlib>
#include <vector>
#include <unistd.h>

#include <pwd.h>

namespace lp = stuttometer::linux_port;

static void test_user_id_parsing() {
    STUTTO_ASSERT(lp::parse_user_id("1000") == uid_t{1000});
    for (const char* bad : {"", "0", "00", "-1", "+5", " 1000", "1000 ", "1e3", "0x3e8", "4294967295",
                            "4294967296", "99999999999999999999", "root"}) {
        STUTTO_ASSERT_MSG(!lp::parse_user_id(bad), bad);
    }
    STUTTO_ASSERT(!lp::parse_user_id(std::string_view("10\00000", 5)));
}

static void test_user_selection() {
    // Any non-root account of this machine will do.
    setpwent();
    const passwd* entry = getpwent();
    while (entry != nullptr && entry->pw_uid == 0) entry = getpwent();
    STUTTO_ASSERT(entry != nullptr);
    const std::string id = std::to_string(entry->pw_uid);
    const std::string name = entry->pw_name;
    const gid_t gid = entry->pw_gid;
    const std::string home = entry->pw_dir;
    endpwent();

    std::string error;
    auto user = lp::select_invoking_user({id.c_str(), nullptr, std::nullopt}, error);
    STUTTO_ASSERT(user && user->name == name && user->gid == gid && user->home == home);
    STUTTO_ASSERT(lp::select_invoking_user({nullptr, id.c_str(), std::nullopt}, error)->name == name);
    STUTTO_ASSERT(lp::select_invoking_user({nullptr, nullptr, name}, error)->name == name);
    // An explicit choice wins, and a broken one is never replaced by a guess.
    STUTTO_ASSERT(!lp::select_invoking_user({id.c_str(), nullptr, "no-such-user-stt"}, error));

    for (const char* bad : {"0", "", "x", "4294967294"}) {
        error.clear();
        STUTTO_ASSERT_MSG(!lp::select_invoking_user({bad, id.c_str(), std::nullopt}, error), bad);
        STUTTO_ASSERT(!error.empty());
    }
    error.clear();
    STUTTO_ASSERT(!lp::select_invoking_user({nullptr, nullptr, std::nullopt}, error));
    STUTTO_ASSERT(error.find("--run-as") != std::string::npos);
    STUTTO_ASSERT(!lp::select_invoking_user({nullptr, nullptr, "root"}, error));
}

static void test_environment_allowlist() {
    for (const char* ok : {"TERM", "LANG", "LC_ALL", "LC_NUMERIC", "TZ", "DISPLAY", "WAYLAND_DISPLAY",
                           "XAUTHORITY", "XDG_RUNTIME_DIR", "NO_COLOR"}) {
        STUTTO_ASSERT_MSG(lp::is_environment_allowed(ok), ok);
    }
    for (const char* bad : {"", "LD_PRELOAD", "LD_LIBRARY_PATH", "VK_ICD_FILENAMES", "VK_LAYER_PATH", "PATH",
                            "HOME", "SUDO_USER", "LIBGL_DRIVERS_PATH", "BASH_ENV", "TERMINFO", "GCONV_PATH",
                            "NLSPATH", "LOCPATH", "LC", "MALLOC_CHECK_"}) {
        STUTTO_ASSERT_MSG(!lp::is_environment_allowed(bad), bad);
    }
}

// The passwd lookup runs as root and may load modules: it must see the reduced environment.
static void test_environment_reset() {
    setenv("LD_PRELOAD", "evil.so", 1);
    setenv("GETCONF_DIR", "/tmp", 1);
    setenv("LANG", "it_IT.UTF-8", 1);
    STUTTO_ASSERT(lp::scrub_environment());
    STUTTO_ASSERT(getenv("LD_PRELOAD") == nullptr && getenv("GETCONF_DIR") == nullptr && getenv("HOME") == nullptr);
    STUTTO_ASSERT(std::string_view(getenv("LANG")) == "it_IT.UTF-8");
    STUTTO_ASSERT(std::string_view(getenv("PATH")) == "/usr/local/bin:/usr/bin:/bin");
    STUTTO_ASSERT(lp::set_account_variables({1000, 1000, "u", "/home/u"}));
    STUTTO_ASSERT(std::string_view(getenv("HOME")) == "/home/u" && std::string_view(getenv("USER")) == "u");
}

static const char* const DROPPED =
    "Name:\tstuttometer\nUid:\t1000\t1000\t1000\t1000\nGid:\t1001\t1001\t1001\t1001\n"
    "CapInh:\t0000000000000000\nCapPrm:\t0000000000000000\nCapEff:\t0000000000000000\n"
    "CapBnd:\t0000000000000000\nCapAmb:\t0000000000000000\nNoNewPrivs:\t1\n";

static std::string verify(std::string status) {
    std::istringstream in(status);
    return lp::find_privilege_leftover(in, {1000, 1001, "u", "/home/u"});
}

static std::string with(std::string_view from, std::string_view to) {
    std::string text = DROPPED;
    const size_t at = text.find(from);
    STUTTO_ASSERT(at != std::string::npos);
    return text.replace(at, from.size(), to);
}

static void test_final_check() {
    STUTTO_ASSERT_MSG(verify(DROPPED).empty(), verify(DROPPED));
    STUTTO_ASSERT(!verify("").empty());
    for (const char* field : {"CapInh", "CapPrm", "CapEff", "CapBnd", "CapAmb"}) {
        const std::string clean = std::string(field) + ":\t0000000000000000";
        STUTTO_ASSERT_MSG(verify(with(clean, std::string(field) + ":\t0000008000000000")).find(field) == 0, field);
        STUTTO_ASSERT_MSG(!verify(with(clean, "Other:\t0")).empty(), field);  // a missing line is a failure
        STUTTO_ASSERT_MSG(!verify(with(clean, std::string(field) + ":\tgarbage")).empty(), field);
    }
    STUTTO_ASSERT(!verify(with("Uid:\t1000\t1000\t1000", "Uid:\t1000\t1000\t0")).empty());  // saved uid
    STUTTO_ASSERT(!verify(with("Uid:\t1000\t1000\t1000\t1000", "Uid:\t1000")).empty());
    STUTTO_ASSERT(!verify(with("Gid:\t1001", "Gid:\t0")).empty());
    STUTTO_ASSERT(!verify(with("NoNewPrivs:\t1", "NoNewPrivs:\t0")).empty());
}

static void test_run_as_extraction() {
    auto run = [](std::vector<std::string> words) {
        std::vector<char*> argv;
        for (auto& word : words) argv.push_back(word.data());
        argv.push_back(nullptr);
        int argc = static_cast<int>(words.size());
        const auto taken = lp::take_run_as_option(argc, argv.data());
        std::string rest;
        for (int i = 0; i < argc; ++i) rest += std::string(argv[static_cast<size_t>(i)]) + "|";
        STUTTO_ASSERT(argv[static_cast<size_t>(argc)] == nullptr);
        return std::pair{taken, rest};
    };
    auto [none, all] = run({"stt", "--quiet"});
    STUTTO_ASSERT(none.valid && !none.user && all == "stt|--quiet|");
    auto [split, rest] = run({"stt", "--run-as", "anna", "-q"});
    STUTTO_ASSERT(split.valid && split.user == "anna" && rest == "stt|-q|");
    auto [joined, rest2] = run({"stt", "-q", "--run-as=anna"});
    STUTTO_ASSERT(joined.valid && joined.user == "anna" && rest2 == "stt|-q|");
    STUTTO_ASSERT(!run({"stt", "--run-as"}).first.valid);
    STUTTO_ASSERT(!run({"stt", "--run-as="}).first.valid);
}

static void test_information_commands() {
    auto info = [](std::vector<const char*> words) {
        return lp::is_information_command(static_cast<int>(words.size()), words.data());
    };
    for (const char* flag : {"--help", "-h", "--version", "-V", "--dump-effective-config", "--check-game", "--check-pid", "--disclaimer"}) {
        STUTTO_ASSERT_MSG(info({"stt", flag}), flag);
    }
    STUTTO_ASSERT(!info({"stt"}));
    STUTTO_ASSERT(!info({"stt", "--self-check"}));
    STUTTO_ASSERT(!info({"--version"}));  // argv[0] is not an option
    STUTTO_ASSERT(!info({"stt", "-t", "--check-pid"}));  // commands come first; here it is a name
}

int main() {
    std::cout << "=== Stuttometer Linux privilege tests ===\n";
    try {
        test_user_id_parsing();
        test_user_selection();
        test_environment_allowlist();
        test_environment_reset();
        test_final_check();
        test_run_as_extraction();
        test_information_commands();
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        return 1;
    }
    std::cout << "All tests PASSED.\n";
    return 0;
}
