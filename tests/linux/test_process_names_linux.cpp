// Nearest existing test: test_cli_args (ProcessWatcher matching). It spawns Win32
// processes and needs main.cpp, so the /proc rules are covered here.
#include "test_common.hpp"
#include "linux/platform_internal.hpp"
#include "stuttometer/internal/process_watcher.hpp"
#include "stuttometer/privilege_utils.hpp"
#include <nlohmann/json.hpp>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <thread>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace li = stuttometer::linux_impl;
namespace fs = std::filesystem;

static void add_fake(const fs::path& root, uint32_t pid, const std::string& comm, const std::string& cmdline) {
    fs::create_directories(root / std::to_string(pid));
    std::ofstream(root / std::to_string(pid) / "comm", std::ios::binary) << comm << '\n';
    std::ofstream(root / std::to_string(pid) / "cmdline", std::ios::binary) << cmdline;
}

static void test_name_selection_and_scan() {
    STUTTO_ASSERT(li::select_process_name("Cyberpunk2077.e", "Z:\\Games\\bin\\Cyberpunk2077.exe") == "Cyberpunk2077.exe");
    STUTTO_ASSERT(li::select_process_name("averylongnative", "/opt/g/averylongnativegame") == "averylongnativegame");
    // Games rename their main thread, which replaces the process name: Unity, Unreal and others.
    STUTTO_ASSERT(li::select_process_name("Main Thread", "Z:\\g\\Aion2.exe") == "Aion2.exe");
    STUTTO_ASSERT(li::select_process_name("Unity Main Thre", "S:\\common\\Moon Sweepers\\MoonSweepers.exe") == "MoonSweepers.exe");
    STUTTO_ASSERT(li::select_process_name("GameThread", "C:\\g\\Game.EXE") == "Game.EXE");
    STUTTO_ASSERT(li::select_process_name("Main Thread", "/opt/g/native_game") == "Main Thread");  // not a Windows program
    STUTTO_ASSERT(li::select_process_name("worker", ".exe") == "worker");
    STUTTO_ASSERT(li::select_process_name("kworker/0:1", "") == "kworker/0:1");
    STUTTO_ASSERT(li::select_process_name("", "/usr/bin/game") == "game");
    STUTTO_ASSERT(li::select_process_name("game", "/x/gameserver") == "game");  // too short to be cut

    const fs::path root = fs::temp_directory_path() / ("stutto_fake_proc_" + std::to_string(getpid()));
    fs::remove_all(root);
    add_fake(root, 10, "Aion2.exe", std::string("Z:\\x\\Aion2.exe\0-a\0", 18));
    add_fake(root, 11, "bad\xff\xfe", std::string("bad\xff\xfe\0", 6));
    add_fake(root, 12, "kthread", "");
    fs::create_directories(root / "self");
    std::vector<li::ProcEntry> found;
    STUTTO_ASSERT(li::scan_processes(found, root.string()));
    STUTTO_ASSERT(found.size() == 2);  // kernel threads / zombies (empty cmdline) are skipped
    STUTTO_ASSERT(li::read_process_name(10, root.string()) == "Aion2.exe");
    STUTTO_ASSERT(li::read_process_name(12, root.string()) == "kthread");
    const std::string hostile = li::read_process_name(11, root.string());
    STUTTO_ASSERT(hostile == "bad\xEF\xBF\xBD\xEF\xBF\xBD");
    nlohmann::json j;
    j["process"] = hostile;
    STUTTO_ASSERT(!j.dump().empty());  // throws on invalid UTF-8
    STUTTO_ASSERT(li::read_process_name(999, root.string()).empty());
    STUTTO_ASSERT(!li::scan_processes(found, (root / "missing").string()));
    fs::create_directory_symlink("13", root / "13");  // unreadable, but not because it has ended
    STUTTO_ASSERT(!li::scan_processes(found, root.string()) && found.empty());
    fs::remove_all(root);
}

// Names are chosen by any local program and end up on the terminal.
static void test_hostile_names() {
    const fs::path root = fs::temp_directory_path() / ("stutto_hostile_proc_" + std::to_string(getpid()));
    const std::string invalid(8000, '\xff'), wide = std::string(254, 'x') + "\xc3\xa8";
    add_fake(root, 20, "a\x1b[2Jb\x7f\xc2\x9b" "c", std::string("sh\0", 3));
    add_fake(root, 21, invalid.substr(0, 15), invalid);
    add_fake(root, 22, wide.substr(0, 15), wide);
    add_fake(root, 23, "noname", std::string("\0-a\0", 4));  // argv[0] may be empty
    add_fake(root, 24, "\x1b\x07", std::string("sh\0", 3));

    STUTTO_ASSERT(li::read_process_name(20, root.string()) == "a[2Jbc");
    STUTTO_ASSERT(li::read_process_name(21, root.string()).size() == 255);  // 85 replacement characters
    STUTTO_ASSERT(li::read_process_name(22, root.string()) == wide.substr(0, 254));  // no half character
    STUTTO_ASSERT(li::is_live_process(23, root.string()) && li::read_process_name(23, root.string()) == "noname");
    std::vector<li::ProcEntry> found;
    STUTTO_ASSERT(li::scan_processes(found, root.string()));
    STUTTO_ASSERT(found.size() == 4);  // the name of 24 has nothing left
    for (const auto& entry : found) STUTTO_ASSERT(entry.name == li::read_process_name(entry.pid, root.string()));
    fs::remove_all(root);
}

static void test_ranking() {
    const std::vector<li::ProcEntry> p = {
        {50, "GameLauncher.exe"}, {40, "Game64.exe"}, {30, "MyGame.exe"}, {60, "game.exe"}, {70, "Game.exe"}};
    auto pick = [&p](std::string_view t, bool exact = false, uint32_t pref = 0) {
        return li::select_process(p, t, exact, pref).pid;
    };
    STUTTO_ASSERT(pick("GAME") == 60);              // exact, .exe optional, lowest pid
    STUTTO_ASSERT(pick("game.exe", false, 70) == 70);  // preferred pid among exact matches
    STUTTO_ASSERT(pick("gamel") == 50);             // prefix
    STUTTO_ASSERT(pick("gam") == 60);               // shortest name, then lowest pid
    STUTTO_ASSERT(pick("ame6") == 40);              // substring
    STUTTO_ASSERT(pick("ame.exe") == 60);           // with .exe there is no prefix tier
    STUTTO_ASSERT(pick("gam", true) == 0);
    STUTTO_ASSERT(pick("nothing") == 0);
    STUTTO_ASSERT(pick("") == 0);
}

// Spawns a copy of this binary under a long name, with a Wine style argv[0].
static pid_t spawn_sleeper(const fs::path& exe) {
    const std::string argv0 = "Z:\\Games\\" + exe.filename().string();
    const pid_t pid = fork();
    if (pid == 0) {
        execl(exe.c_str(), argv0.c_str(), "--sleep", static_cast<char*>(nullptr));
        _exit(127);
    }
    return pid;
}

static void test_live_process_and_watcher() {
    const std::string name = "StuttòLong😀Game" + std::to_string(getpid()) + ".exe";
    const fs::path dir = fs::temp_directory_path() / ("stutto_live_" + std::to_string(getpid()));
    fs::create_directories(dir);
    fs::create_symlink(fs::read_symlink("/proc/self/exe"), dir / name);
    const pid_t child = spawn_sleeper(dir / name);
    STUTTO_ASSERT(child > 0);
    const std::string cmdline_path = "/proc/" + std::to_string(child) + "/cmdline";
    for (int i = 0; i < 200; ++i) {  // wait for exec
        std::string argv0;
        std::ifstream in(cmdline_path);
        std::getline(in, argv0, '\0');
        if (argv0.rfind("Z:\\", 0) == 0) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const uint32_t pid = static_cast<uint32_t>(child);
    const std::string stem = name.substr(0, name.size() - 4);
    STUTTO_ASSERT(stuttometer::get_process_name_by_pid(pid) == name);
    STUTTO_ASSERT(stuttometer::resolve_process_name_to_pid(stem) == pid);
    STUTTO_ASSERT(stuttometer::resolve_process_name_to_pid("C:\\dir\\" + name) == pid);
    stuttometer::ProcessWatcher watcher;
    STUTTO_ASSERT(watcher.set_target_for_test(stem));
    STUTTO_ASSERT(watcher.find_target_pid_snapshot() == pid);

    kill(child, SIGKILL);
    waitpid(child, nullptr, 0);
    STUTTO_ASSERT(watcher.find_target_pid_snapshot() == 0);
    STUTTO_ASSERT(stuttometer::resolve_process_name_to_pid(stem) == 0);  // cached pid is revalidated
    STUTTO_ASSERT(stuttometer::get_process_name_by_pid(0) == "PID_0");
    fs::remove_all(dir);
}

static pid_t fork_named(const std::string& comm) {
    const pid_t pid = fork();
    if (pid == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        prctl(PR_SET_NAME, comm.c_str());
        _exit(pause());
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    return pid;
}

// Out of descriptors, no process can be read: that is not the same as "the game has exited".
static void test_failed_scan_keeps_target() {
    const std::string id = std::to_string(getpid()), name = "ev[2J" + id;
    const uint32_t pid = static_cast<uint32_t>(fork_named("ev\x1b[2J" + id));
    stuttometer::ProcessWatcher watcher;
    STUTTO_ASSERT(watcher.set_target_for_test(name));
    STUTTO_ASSERT(watcher.find_target_pid_snapshot() == pid);  // the watcher sees the name as printed
    STUTTO_ASSERT(stuttometer::resolve_process_name_to_pid(name) == pid);
    int detached = 0;
    stuttometer::WatcherCallbacks callbacks{};
    callbacks.try_detach = [](uint32_t, void* count) { ++*static_cast<int*>(count); return true; };
    callbacks.is_waiting = [](void*) { return true; };  // short poll interval
    callbacks.user_data = &detached;
    watcher.start(name, callbacks, false, pid);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    rlimit old{};
    getrlimit(RLIMIT_NOFILE, &old);
    const int last_fd = dup(0);
    const rlimit one_left{static_cast<rlim_t>(last_fd) + 1, old.rlim_max};  // enough for /proc only
    close(last_fd);
    const uint64_t polls = watcher.get_poll_count_for_test();
    setrlimit(RLIMIT_NOFILE, &one_left);
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    setrlimit(RLIMIT_NOFILE, &old);
    const bool polled = watcher.get_poll_count_for_test() > polls + 1;
    const bool attached = watcher.attached_pid_for_test() == pid;
    watcher.stop();
    kill(static_cast<pid_t>(pid), SIGKILL);
    wait(nullptr);
    STUTTO_ASSERT(polled && detached == 0 && attached);
}

static void test_owner_line() {
    const auto owned = [](std::string_view status) { return li::has_only_uid(status, 1000); };
    STUTTO_ASSERT(owned("Name:\tgame\nUid:\t1000\t1000\t1000\t1000\nGid:\t5\n"));
    STUTTO_ASSERT(li::is_owned_by(static_cast<uint32_t>(getpid()), getuid()));
    for (const char* status : {
             "", "Name:\tgame\n", "Uid:\t1000\t1000\t1000\n",             // no line, or not a line of its own
             "Name:\tgame\nUid:", "Name:\tgame\nUid:\t1000\t1000",       // cut
             "Name:\tgame\nUid:\t1000\t0\t1000\t0\n", "Name:\tgame\nUid:\t1000\t1000\t0\t0\n",  // setuid
             "Name:\tgame\nUid:\tx\t1000\t1000\n", "Name:\tgame\nUid:\t-1000\t1000\t1000\n",
             "Name:\tgame\nUid:\t1000x\t1000\t1000\n", "Name:\tgame\nUid:\t1000\n1000\n1000\n",
             "Name:\tgame\nUid:\t4294968296\t4294968296\t4294968296\n"}) {  // 2^32 + 1000
        STUTTO_ASSERT_MSG(!owned(status), status);
    }
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--sleep") {
        std::this_thread::sleep_for(std::chrono::seconds(20));
        return 0;
    }
    std::cout << "=== Stuttometer Linux process name tests ===\n";
    try {
        test_name_selection_and_scan();
        test_hostile_names();
        test_ranking();
        test_owner_line();
        test_failed_scan_keeps_target();
        test_live_process_and_watcher();
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        return 1;
    }
    std::cout << "All tests PASSED.\n";
    return 0;
}
