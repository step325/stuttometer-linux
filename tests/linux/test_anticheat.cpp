// Recognition of anti-cheats in a game folder and in a live process.
// Nearest existing test: test_process_names_linux. It reads names below a fake /proc; this needs game
// folders on disk and real processes with their own environment, program file and libraries.
#include "test_common.hpp"
#include "linux/anticheat/game_location.hpp"
#include "linux/anticheat/inspection.hpp"
#include "linux/anticheat/signatures.hpp"

#include <algorithm>
#include <csignal>
#include <filesystem>
#include <fstream>

#include <sys/mman.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace stuttometer::linux_port;
namespace fs = std::filesystem;

static fs::path g_dir;

static void touch(const fs::path& path, std::string_view text = "x") {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

static bool found(const GameInspection& result, std::string_view name, EvidenceKind kind, std::string_view evidence) {
    return std::any_of(result.findings.begin(), result.findings.end(), [&](const AntiCheatFinding& item) {
        return item.name == name && item.kind == kind && item.evidence == evidence;
    });
}

static bool same(const char* text, std::string_view expected) { return text != nullptr && text == expected; }

static void test_signatures() {
    STUTTO_ASSERT(same(match_anticheat_name("EasyAntiCheat_EOS_Setup.exe"), "Easy Anti-Cheat"));
    STUTTO_ASSERT(same(match_anticheat_name("easyanticheat_x64.so"), "Easy Anti-Cheat"));
    STUTTO_ASSERT(same(match_anticheat_name("libEasyAntiCheat.so"), "Easy Anti-Cheat"));
    STUTTO_ASSERT(same(match_anticheat_name("start_protected_game.exe"), "Easy Anti-Cheat"));
    STUTTO_ASSERT(same(match_anticheat_name("BEClient_x64.so"), "BattlEye"));
    STUTTO_ASSERT(same(match_anticheat_name("BattlEye"), "BattlEye"));
    STUTTO_ASSERT(same(match_anticheat_name("GAMEMON64.des"), "nProtect GameGuard"));
    STUTTO_ASSERT(same(match_anticheat_name("xmag_x64.xem"), "XIGNCODE3"));
    STUTTO_ASSERT(same(match_anticheat_name("vgk.sys"), "Vanguard"));
    STUTTO_ASSERT(same(match_anticheat_name("EAAntiCheat.GameServiceLauncher.exe"), "EA anticheat"));
    STUTTO_ASSERT(same(match_anticheat_name("AntiCheatExpert"), "Anti-Cheat Expert"));
    STUTTO_ASSERT(same(match_anticheat_name("pbcl.dll"), "PunkBuster"));
    STUTTO_ASSERT(same(match_anticheat_name("BlackCipher64.aes"), "Nexon Game Security"));
    STUTTO_ASSERT(same(match_anticheat_name("NCGuard"), "NCGuard"));
    for (const char* name : {"", ".", "game.exe", "xem", "beginner.dll", "data.des", "eac.wav", "battle", "libvulkan.so.1"}) {
        STUTTO_ASSERT_MSG(match_anticheat_name(name) == nullptr, name);
    }
    STUTTO_ASSERT(same(match_anticheat_path("Z:\\g\\BattlEye\\x.dll"), "BattlEye"));
    STUTTO_ASSERT(match_anticheat_path("/home/a/game/data.pak") == nullptr);

    STUTTO_ASSERT(same(find_anticheat_of_steam_app(730), "VAC"));
    STUTTO_ASSERT(same(find_anticheat_of_steam_app(10), "VAC"));  // the first one
    for (const uint32_t none : {0U, 1U, 431240U, UINT32_MAX}) STUTTO_ASSERT(find_anticheat_of_steam_app(none) == nullptr);
}

static void test_steam_metadata() {
    STUTTO_ASSERT(steam_game_root("/s/steamapps/common/My Game/bin/x64/g.exe") == "/s/steamapps/common/My Game");
    STUTTO_ASSERT(steam_game_root("/s/SteamApps/common/My Game") == "/s/SteamApps/common/My Game");
    STUTTO_ASSERT(steam_game_root("/s/steamapps/common/").empty() && steam_game_root("/s/steamapps").empty());
    STUTTO_ASSERT(steam_game_root("/s/steamapps/common/Proton - Experimental/files/bin/wine64").empty());
    STUTTO_ASSERT(steam_game_root("/s/steamapps/common/SteamLinuxRuntime_4/x").empty());

    const std::string manifest = "\"AppState\"\n{\n\t\"appid\"\t\t\"730\"\n\t\"name\"\t\t\"A\"\n\t\"installdir\"\t\t\"My Game\"\n}\n";
    STUTTO_ASSERT(parse_app_manifest(manifest, "My Game") == 730U);
    STUTTO_ASSERT(!parse_app_manifest(manifest, "Other") && !parse_app_manifest("", "") && !parse_app_manifest("\"appid\"", "x"));
    STUTTO_ASSERT(parse_positive_number("4294967295") == UINT32_MAX);
    for (const char* bad : {"", "0", "-1", "12x", " 12", "4294967296"}) STUTTO_ASSERT_MSG(!parse_positive_number(bad), bad);

    ProcessFacts facts;
    using namespace std::string_view_literals;
    parse_environment("HOME=/h\0SteamAppId=0\0SteamGameId=99999999999\0STEAM_COMPAT_APP_ID=730\0WINEPREFIX=/p\0broken\0=\0"sv, facts);
    STUTTO_ASSERT(facts.steam_app_id == 730U && facts.wine_prefix == "/p" && facts.install_path.empty());
}

static void test_folder() {
    const fs::path clean = g_dir / "clean";
    touch(clean / "bin/game.exe");
    touch(clean / "data/level.pak");
    GameInspection result = inspect_game_folder(clean);
    STUTTO_ASSERT(result.verdict == AntiCheatVerdict::NONE_RECOGNIZED && result.allows_probes());
    STUTTO_ASSERT(describe_inspection(result).find("does not mean") != std::string::npos);

    touch(clean / "Game/Binaries/Win64/EasyAntiCheat/Settings.json");
    touch(clean / "BattlEye/BEService_x64.exe");
    result = inspect_game_folder(clean.string() + "/");
    STUTTO_ASSERT(result.verdict == AntiCheatVerdict::ANTI_CHEAT && !result.allows_probes());
    STUTTO_ASSERT(result.findings.size() == 2);
    STUTTO_ASSERT(found(result, "Easy Anti-Cheat", EvidenceKind::FILE, "Game/Binaries/Win64/EasyAntiCheat"));
    STUTTO_ASSERT(found(result, "BattlEye", EvidenceKind::FILE, "BattlEye"));
    STUTTO_ASSERT(describe_inspection(result).find("Win64/EasyAntiCheat") != std::string::npos);

    // What cannot be read to the end is not "clean".
    STUTTO_ASSERT(inspect_game_folder((g_dir / "missing").string()).verdict == AntiCheatVerdict::UNDETERMINED);
    STUTTO_ASSERT(inspect_game_folder((clean / "bin/game.exe").string()).verdict == AntiCheatVerdict::UNDETERMINED);
    fs::create_directories(g_dir / "empty");
    STUTTO_ASSERT(inspect_game_folder((g_dir / "empty").string()).allows_probes());
    const fs::path large = g_dir / "large";
    for (int i = 0; i < 20; ++i) touch(large / std::to_string(i));
    result = inspect_game_folder(large, {.max_entries = 10});
    STUTTO_ASSERT(result.verdict == AntiCheatVerdict::UNDETERMINED && !result.allows_probes() && !result.reason.empty());
    const std::atomic<bool> cancel{true};
    STUTTO_ASSERT(inspect_game_folder(large, {.cancel = &cancel}).verdict == AntiCheatVerdict::UNDETERMINED);
    fs::create_directory_symlink(large, large / "loop");  // not followed
    STUTTO_ASSERT(inspect_game_folder(large).allows_probes());

    // A folder that is there and cannot be read may hold anything: a doubt, not "clean".
    if (getuid() != 0) {
        const fs::path locked = g_dir / "locked";
        touch(locked / "bin/game.exe");
        fs::create_directories(locked / "private");
        chmod((locked / "private").c_str(), 0);
        STUTTO_ASSERT(inspect_game_folder(locked.string()).verdict == AntiCheatVerdict::UNDETERMINED);
        chmod((locked / "private").c_str(), 0700);
        STUTTO_ASSERT(inspect_game_folder(locked.string()).allows_probes());
    }
}

static void test_steam_folder() {
    const fs::path apps = g_dir / "lib/steamapps";
    touch(apps / "common/Valve Thing/game/bin/x");
    touch(apps / "appmanifest_730.acf", "\"AppState\"\n{\n\"appid\" \"730\"\n\"installdir\" \"Valve Thing\"\n}\n");
    touch(apps / "appmanifest_1.acf", "\"AppState\"\n{\n\"appid\" \"431240\"\n\"installdir\" \"Golf\"\n}\n");
    const GameInspection result = inspect_game_folder((apps / "common/Valve Thing/game").string());
    STUTTO_ASSERT(result.verdict == AntiCheatVerdict::ANTI_CHEAT);  // no file tells: only the AppID
    STUTTO_ASSERT(found(result, "VAC", EvidenceKind::STEAM_APP_ID, "730") && result.steam_app_id == 730U);
    STUTTO_ASSERT(result.game_dir == (apps / "common/Valve Thing").string());
    touch(apps / "common/Golf/golf.exe");
    STUTTO_ASSERT(inspect_game_folder((apps / "common/Golf").string()).allows_probes());
    // A list of games that cannot be read to the end may hide the AppID that tells.
    if (getuid() != 0) {
        const fs::path hidden = apps / "appmanifest_2.acf";
        touch(hidden, "\"AppState\"\n{\n\"appid\" \"730\"\n\"installdir\" \"Golf\"\n}\n");
        chmod(hidden.c_str(), 0);
        STUTTO_ASSERT(inspect_game_folder((apps / "common/Golf").string()).verdict == AntiCheatVerdict::UNDETERMINED);
        fs::remove(hidden);
        STUTTO_ASSERT(inspect_game_folder((apps / "common/Golf").string()).allows_probes());
    }
    // Moved to another place and linked back: only the path below the library tells its number.
    touch(g_dir / "moved/Valve Thing/bin/x");
    fs::create_directories(g_dir / "lib2/steamapps/common");
    fs::create_directory_symlink(g_dir / "moved/Valve Thing", g_dir / "lib2/steamapps/common/Valve Thing");
    fs::copy_file(apps / "appmanifest_730.acf", g_dir / "lib2/steamapps/appmanifest_730.acf");
    for (const char* folder : {"lib2/steamapps/common/Valve Thing", "lib2/steamapps/common/Valve Thing/bin"}) {
        STUTTO_ASSERT_MSG(found(inspect_game_folder((g_dir / folder).string()), "VAC", EvidenceKind::STEAM_APP_ID, "730"), folder);
    }
    // Beside the folder that was chosen, as for a running game.
    touch(g_dir / "solo/EasyAntiCheat/x");
    touch(g_dir / "solo/Binaries/Win64/game.exe");
    STUTTO_ASSERT(inspect_game_folder((g_dir / "solo/Binaries/Win64").string()).verdict == AntiCheatVerdict::ANTI_CHEAT);
    touch(g_dir / "loose/steam_appid.txt", "730\r\n");
    STUTTO_ASSERT(found(inspect_game_folder((g_dir / "loose").string()), "VAC", EvidenceKind::STEAM_APP_ID, "730"));
}

static void test_game_folders() {
    const auto first = [](const ProcessFacts& facts) {
        const auto folders = find_game_folders(facts, "/home/p");
        return folders.empty() ? std::string("none") : folders[0].path;
    };
    ProcessFacts proton;
    proton.executable = "/s/steamapps/common/Proton 10/files/bin/wine64-preloader";
    proton.arguments = {"S:\\common\\Moon Game\\moon.exe"};
    proton.working_dir = "/s/steamapps/common/Moon Game";
    STUTTO_ASSERT(is_windows_game(proton) && first(proton) == "/s/steamapps/common/Moon Game");
    proton.install_path = "/t/steamapps/common/Moon Game";
    STUTTO_ASSERT(first(proton) == "/t/steamapps/common/Moon Game");

    ProcessFacts wine;
    wine.executable = "/usr/bin/wine64-preloader";
    wine.arguments = {"Z:\\games\\Foo\\bin\\foo.exe", "-w"};
    STUTTO_ASSERT(first(wine) == "/games/Foo/bin");
    wine.arguments = {"foo.exe"};  // nothing to go by
    STUTTO_ASSERT(first(wine) == "none" && is_windows_game(wine));
    wine.mapped_files = {"/w/drive_c/windows/system32/explorer.exe", "/w/drive_c/Foo/foo.exe"};
    STUTTO_ASSERT(first(wine) == "/w/drive_c/Foo");

    ProcessFacts native;
    native.executable = "/usr/bin/vkcube";
    native.working_dir = "/home/p";
    STUTTO_ASSERT(first(native) == "none" && !is_windows_game(native));
    native.executable = "/home/p/Games/foo/bin/foo";
    STUTTO_ASSERT(first(native) == "/home/p/Games/foo/bin");
}

// A copy of a system program, started with its own environment.
class Program {
public:
    Program(const fs::path& path, std::vector<std::string> environment, const fs::path& working_dir = "/") {
        fs::create_directories(path.parent_path());
        fs::copy_file("/usr/bin/sleep", path, fs::copy_options::overwrite_existing);
        std::vector<char*> env;
        for (std::string& item : environment) env.push_back(item.data());
        env.push_back(nullptr);
        int ready[2];
        STUTTO_ASSERT(pipe2(ready, O_CLOEXEC) == 0);
        pid_ = fork();
        if (pid_ == 0) {
            char name[] = "sleep", time[] = "60";
            char* const arguments[] = {name, time, nullptr};
            if (chdir(working_dir.c_str()) == 0) execve(path.c_str(), arguments, env.data());
            _exit(1);
        }
        close(ready[1]);
        char byte = 0;
        STUTTO_ASSERT(read(ready[0], &byte, 1) == 0);  // closed by the exec
        close(ready[0]);
    }
    ~Program() {
        kill(pid_, SIGKILL);
        waitpid(pid_, nullptr, 0);
    }
    uint32_t pid() const { return static_cast<uint32_t>(pid_); }

private:
    pid_t pid_{-1};
};

static void test_process() {
    const fs::path game = g_dir / "native/foo";
    {
        const Program program(game / "bin/foo", {});
        STUTTO_ASSERT_MSG(inspect_game_process(program.pid()).allows_probes(),
                          describe_inspection(inspect_game_process(program.pid())));
        touch(game / "EasyAntiCheat/x");  // beside bin, where the program is
        const GameInspection result = inspect_game_process(program.pid());
        STUTTO_ASSERT(result.verdict == AntiCheatVerdict::ANTI_CHEAT);
        STUTTO_ASSERT(found(result, "Easy Anti-Cheat", EvidenceKind::FILE, "EasyAntiCheat"));
        // The neighbours of the game are other games.
        const Program neighbour(g_dir / "native/bar/bar", {});
        STUTTO_ASSERT(inspect_game_process(neighbour.pid()).allows_probes());
    }
    // The folder above the program is searched for names: when it cannot be listed, that is a doubt.
    if (getuid() != 0) {
        const fs::path shut = g_dir / "native/shut";
        const Program program(shut / "bin/prog", {});
        STUTTO_ASSERT(inspect_game_process(program.pid()).allows_probes());
        chmod(shut.c_str(), 0100);  // may be entered, not listed
        const AntiCheatVerdict verdict = inspect_game_process(program.pid()).verdict;
        chmod(shut.c_str(), 0700);
        STUTTO_ASSERT(verdict == AntiCheatVerdict::UNDETERMINED);
    }
    // Looked at right after its exec, when its environment may still read as empty.
    const Program by_id(g_dir / "native/by_id/x", {"SteamAppId=730"});
    STUTTO_ASSERT(found(inspect_game_process(by_id.pid()), "VAC", EvidenceKind::STEAM_APP_ID, "730"));
    const Program by_path(g_dir / "native/by_path/x", {"STEAM_COMPAT_INSTALL_PATH=" + game.string()});
    STUTTO_ASSERT(inspect_game_process(by_path.pid()).verdict == AntiCheatVerdict::ANTI_CHEAT);

    STUTTO_ASSERT(inspect_game_process(1).verdict == AntiCheatVerdict::UNDETERMINED || getuid() == 0);
    STUTTO_ASSERT(inspect_game_process(0x7FFFFFFF).verdict == AntiCheatVerdict::UNDETERMINED);
    STUTTO_ASSERT(inspect_loaded_modules(0x7FFFFFFF).verdict == AntiCheatVerdict::UNDETERMINED);
}

static void test_loaded_modules() {
    const auto self = static_cast<uint32_t>(getpid());
    STUTTO_ASSERT(inspect_loaded_modules(self).allows_probes());
    // Wine maps the sections of a DLL as data at times: any mapping counts, not only code.
    const fs::path module = g_dir / "elsewhere/easyanticheat_x64.dll";
    touch(module, std::string(4096, 'x'));
    const int fd = open(module.c_str(), O_RDONLY | O_CLOEXEC);
    void* const mapped = mmap(nullptr, 4096, PROT_READ, MAP_PRIVATE, fd, 0);
    STUTTO_ASSERT(mapped != MAP_FAILED);
    close(fd);
    STUTTO_ASSERT(found(inspect_loaded_modules(self), "Easy Anti-Cheat", EvidenceKind::MODULE, "easyanticheat_x64.dll"));
    fs::remove(module);  // "(deleted)" hides nothing
    STUTTO_ASSERT(inspect_loaded_modules(self).verdict == AntiCheatVerdict::ANTI_CHEAT);
    munmap(mapped, 4096);
    STUTTO_ASSERT(inspect_loaded_modules(self).allows_probes());
}

int main() {
    std::cout << "=== Stuttometer Linux anti-cheat recognition tests ===\n";
    std::string dir = fs::temp_directory_path() / "stt_game_XXXXXX";
    if (mkdtemp(dir.data()) == nullptr) return 1;
    g_dir = dir;
    int code = 0;
    try {
        test_signatures();
        test_steam_metadata();
        test_folder();
        test_steam_folder();
        test_game_folders();
        test_process();
        test_loaded_modules();
        std::cout << "All tests PASSED.\n";
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        code = 1;
    }
    fs::remove_all(dir);
    return code;
}
