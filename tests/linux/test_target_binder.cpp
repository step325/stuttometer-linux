// Choosing the functions to probe in a live process: ownership, replaced files, options.
// test_probe_resolver covers the parsers with files only; this needs children that map libraries.
#include "test_common.hpp"
#include "linux/capture/elf_symbols.hpp"
#include "linux/capture/process_maps.hpp"
#include "linux/capture/target_binder.hpp"

#include <csignal>
#include <filesystem>

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>

using namespace stuttometer::linux_port;

#ifndef STT_FAKE_LIB_DIR
#error "STT_FAKE_LIB_DIR must point to the fake graphics libraries"
#endif

static const std::string LIB_DIR = STT_FAKE_LIB_DIR;

static UniqueFd open_file(const std::string& path) {
    UniqueFd fd(open(path.c_str(), O_RDONLY | O_CLOEXEC));
    STUTTO_ASSERT_MSG(static_cast<bool>(fd), path);
    return fd;
}

struct Placed {
    int pid;
    CallSite site;
};

// A child that maps the given library and waits; killed at the end of the scope.
class Child {
public:
    explicit Child(const std::string& library) {
        int ready[2];
        STUTTO_ASSERT(pipe2(ready, O_CLOEXEC) == 0);
        pid_ = fork();
        if (pid_ == 0) {
            const char ok = dlopen(library.c_str(), RTLD_NOW) != nullptr ? 'y' : 'n';
            if (write(ready[1], &ok, 1) != 1) _exit(1);
            for (;;) pause();
        }
        char answer = 0;
        const bool told = read(ready[0], &answer, 1) == 1;
        close(ready[0]);
        close(ready[1]);
        STUTTO_ASSERT(told && answer == 'y');
    }
    ~Child() { stop(); }
    void stop() {
        if (pid_ <= 0) return;
        kill(pid_, SIGKILL);
        waitpid(pid_, nullptr, 0);
        pid_ = -1;
    }
    uint32_t pid() const { return static_cast<uint32_t>(pid_); }

private:
    pid_t pid_{-1};
};

static DriverOffsets driver_offsets(uint64_t offset) {
    struct stat info {};
    const std::string path = std::filesystem::canonical(LIB_DIR + "/libfake_icd.so");
    STUTTO_ASSERT(stat(path.c_str(), &info) == 0);
    DriverOffsets offsets;
    offsets.files.push_back({info.st_dev, info.st_ino, path, {{offset, STT_API_VK_PRESENT, false}}});
    return offsets;
}

static uint64_t any_code_offset(const std::string& path) {
    const UniqueFd fd = open_file(path);
    const auto elf = ElfFile::read(fd.get());
    for (uint64_t offset = 0; offset < 1U << 20; offset += 16) {
        if (elf->is_code_offset(offset)) return offset;
    }
    STUTTO_ASSERT(false);
    return 0;
}

static ProbeGuard clear_guard() {
    const auto clear = [](uint32_t) { return GameInspection{.verdict = AntiCheatVerdict::NONE_RECOGNIZED}; };
    return {clear, clear, [](uint32_t) { return std::string("same"); }};
}

static void test_binder() {
    std::vector<Placed> placed;
    int alive = 0;
    const auto attach = [&](int pid, int fd, const CallSite& site) {
        STUTTO_ASSERT(fcntl(fd, F_GETFD) != -1);
        placed.push_back({pid, site});
        ++alive;
        return std::shared_ptr<void>(&alive, [](void* count) { --*static_cast<int*>(count); });
    };
    Child game(LIB_DIR + "/libfakevulkan.so");
    TargetBinder binder(getuid(), true, attach, clear_guard());
    binder.scan();
    STUTTO_ASSERT(placed.empty());  // nothing before bind

    STUTTO_ASSERT(binder.bind(game.pid()) == BindResult::BOUND);
    binder.scan();
    STUTTO_ASSERT(placed.size() == 4 && binder.has_present_probe());  // the four exports of the loader
    STUTTO_ASSERT(placed[0].pid == static_cast<int>(game.pid()));
    binder.scan();
    STUTTO_ASSERT(placed.size() == 4);  // never twice

    const uint64_t code = any_code_offset(LIB_DIR + "/libfake_icd.so");
    binder.set_drivers(driver_offsets(0));  // the ELF header is not code
    binder.scan();
    STUTTO_ASSERT(placed.size() == 4);
    DriverOffsets other_device = driver_offsets(code);
    other_device.files[0].device ^= 1;  // same inode number on another file system
    binder.set_drivers(other_device);
    binder.scan();
    STUTTO_ASSERT(placed.size() == 4);
    binder.set_drivers(driver_offsets(code));
    binder.scan();
    STUTTO_ASSERT(placed.size() == 5 && placed[4].site.file_offset == code);

    binder.on_function_address(game.pid() + 1, STT_API_VK_PRESENT, 0x1000);  // not the target
    binder.on_function_address(game.pid(), STT_API_VK_PRESENT, 0x10);        // not mapped
    STUTTO_ASSERT(placed.size() == 5);

    STUTTO_ASSERT(binder.is_target_alive());
    game.stop();
    STUTTO_ASSERT(!binder.is_target_alive());
    STUTTO_ASSERT(alive == 5);
    binder.unbind();
    STUTTO_ASSERT(alive == 0 && !binder.has_present_probe());
}

static void test_binder_refusals() {
    const auto never = [](int, int, const CallSite&) -> std::shared_ptr<void> {
        STUTTO_ASSERT_MSG(false, "no probe may be placed");
        return nullptr;
    };
    Child game(LIB_DIR + "/libfakevulkan.so");
    TargetBinder stranger(getuid() + 1, true, never, clear_guard());
    STUTTO_ASSERT(stranger.bind(game.pid()) == BindResult::FOREIGN_USER);
    stranger.scan();
    if (getuid() != 0) {
        TargetBinder own(getuid(), true, never, clear_guard());
        STUTTO_ASSERT(own.bind(1) == BindResult::FOREIGN_USER);
    }
    TargetBinder gone(getuid(), true, never, clear_guard());
    const uint32_t pid = game.pid();
    game.stop();
    STUTTO_ASSERT(gone.bind(pid) == BindResult::GONE);
    gone.scan();
}

// A driver update under a running game: the new file has other offsets than the mapped code.
static void test_binder_stale_driver(const std::string& dir) {
    namespace fs = std::filesystem;
    for (const char* name : {"/libfakevulkan.so", "/libfake_icd.so"}) fs::copy_file(LIB_DIR + name, dir + name);
    Child game(dir + "/libfakevulkan.so");
    fs::remove(dir + "/libfake_icd.so");
    fs::copy_file(LIB_DIR + "/libfake_icd.so", dir + "/libfake_icd.so");

    std::vector<stt_api> placed;
    TargetBinder binder(getuid(), true, [&](int, int, const CallSite& site) {
        placed.push_back(site.api);
        return std::make_shared<int>(0);
    }, clear_guard());
    STUTTO_ASSERT(binder.bind(game.pid()) == BindResult::BOUND);
    DriverOffsets drivers = driver_offsets(any_code_offset(dir + "/libfake_icd.so"));
    struct stat info {};
    STUTTO_ASSERT(stat((dir + "/libfake_icd.so").c_str(), &info) == 0);
    drivers.files[0] = {info.st_dev, info.st_ino, dir + "/libfake_icd.so", drivers.files[0].sites};
    binder.scan();
    const size_t exports = placed.size();
    STUTTO_ASSERT(!binder.has_stale_library());
    binder.set_drivers(drivers);
    binder.scan();
    STUTTO_ASSERT(placed.size() == exports);
    STUTTO_ASSERT(binder.has_stale_library());
}

static void test_binder_options() {
    std::vector<stt_api> placed;
    const auto attach = [&](int, int, const CallSite& site) {
        placed.push_back(site.api);
        return std::make_shared<int>(0);
    };
    Child game(LIB_DIR + "/libfakevulkan.so");
    TargetBinder frames_only(getuid(), false, attach, clear_guard());
    STUTTO_ASSERT(frames_only.bind(game.pid()) == BindResult::BOUND);
    frames_only.scan();
    STUTTO_ASSERT(placed.size() == 2);  // present and vkGetDeviceProcAddr, no pipelines
}

// The guard decides: nothing is placed before it says yes, and all is removed when it says no.
static void test_binder_guard() {
    const GameInspection clear{.verdict = AntiCheatVerdict::NONE_RECOGNIZED};
    const GameInspection found{.verdict = AntiCheatVerdict::ANTI_CHEAT, .findings = {{"BattlEye", EvidenceKind::MODULE, "x"}}};
    const GameInspection unclear{.verdict = AntiCheatVerdict::UNDETERMINED, .reason = "r"};
    GameInspection at_bind = found, later = clear;
    std::string program = "a";
    int alive = 0, inspections = 0;
    const auto attach = [&alive](int, int, const CallSite&) {
        ++alive;
        return std::shared_ptr<void>(&alive, [](void* count) { --*static_cast<int*>(count); });
    };
    const ProbeGuard guard{[&](uint32_t) { ++inspections; return at_bind; }, [&](uint32_t) { return later; },
                           [&](uint32_t) { return program; }};
    Child game(LIB_DIR + "/libfakevulkan.so");
    TargetBinder binder(getuid(), true, attach, guard);
    const auto refused = [&](AntiCheatVerdict verdict) {
        binder.scan();
        for (const FileMapping& mapping : read_mappings(game.pid())) {
            binder.on_function_address(game.pid(), STT_API_VK_PRESENT, mapping.start);
        }
        return alive == 0 && !binder.recheck() && binder.probe_count() == 0 && binder.refusal().verdict == verdict;
    };
    STUTTO_ASSERT(binder.bind(game.pid()) == BindResult::REFUSED && refused(AntiCheatVerdict::ANTI_CHEAT));
    at_bind = unclear;
    STUTTO_ASSERT(binder.bind(game.pid()) == BindResult::REFUSED && refused(AntiCheatVerdict::UNDETERMINED));

    for (const auto& [verdict, path] : {std::pair(found, 0), std::pair(unclear, 1), std::pair(found, 2)}) {
        at_bind = later = clear;
        STUTTO_ASSERT(binder.bind(game.pid()) == BindResult::BOUND && binder.refusal().allows_probes());
        binder.scan();
        STUTTO_ASSERT(alive == 4);
        later = verdict;  // loaded while the game runs
        if (path == 0) binder.recheck();
        if (path == 1) binder.scan();
        if (path == 2) binder.on_function_address(game.pid(), STT_API_VK_PRESENT, 0x1000);
        STUTTO_ASSERT_MSG(alive == 0, path);
        STUTTO_ASSERT(refused(verdict.verdict));
    }

    // The process starts another program: the whole check again, without probes meanwhile.
    at_bind = later = clear;
    STUTTO_ASSERT(binder.bind(game.pid()) == BindResult::BOUND);
    binder.scan();
    inspections = 0;
    program = "b";
    STUTTO_ASSERT(binder.recheck() && alive == 0 && inspections == 1);
    binder.scan();
    STUTTO_ASSERT(alive == 4 && inspections == 1);
    program = "c";
    at_bind = found;
    STUTTO_ASSERT(!binder.recheck() && refused(AntiCheatVerdict::ANTI_CHEAT));

    // Without a guard a process can be followed, never probed.
    TargetBinder unguarded(getuid(), true, attach, {});
    STUTTO_ASSERT(unguarded.bind(game.pid()) == BindResult::BOUND && unguarded.is_target_alive());
    unguarded.scan();
    unguarded.on_function_address(game.pid(), STT_API_VK_PRESENT, 0x1000);
    STUTTO_ASSERT(alive == 0);
}

int main() {
    std::cout << "=== Stuttometer Linux target binder tests ===\n";
    std::string dir = std::filesystem::temp_directory_path() / "stt_binder_XXXXXX";
    if (mkdtemp(dir.data()) == nullptr) return 1;
    int code = 0;
    try {
        test_binder();
        test_binder_refusals();
        test_binder_guard();
        test_binder_stale_driver(dir);
        test_binder_options();
        std::cout << "All tests PASSED.\n";
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        code = 1;
    }
    std::filesystem::remove_all(dir);
    return code;
}
