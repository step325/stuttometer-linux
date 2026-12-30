// Launches stuttometer-vkprobe: no shell, absolute path, own environment, bounded output.
#include "linux/capture/vk_offsets.hpp"
#include "linux/capture/unique_fd.hpp"

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace stuttometer::linux_port {

namespace {

using Clock = std::chrono::steady_clock;
constexpr size_t MAX_OUTPUT_BYTES = 64 * 1024;

struct SpawnSetup {
    posix_spawn_file_actions_t actions{};
    posix_spawnattr_t attributes{};
    SpawnSetup() {
        posix_spawn_file_actions_init(&actions);
        posix_spawnattr_init(&attributes);
    }
    ~SpawnSetup() {
        posix_spawn_file_actions_destroy(&actions);
        posix_spawnattr_destroy(&attributes);
    }
    SpawnSetup(const SpawnSetup&) = delete;
    SpawnSetup& operator=(const SpawnSetup&) = delete;
};

// pkexec passes no display on. We are the user again here, so what started us can be asked: the launcher or a shell.
std::optional<std::string> parent_variable(const std::string& name) {
    std::ifstream file("/proc/" + std::to_string(getppid()) + "/environ", std::ios::binary);
    for (std::string entry; std::getline(file, entry, '\0');) {
        if (entry.starts_with(name + "=")) return entry.substr(name.size() + 1);
    }
    return std::nullopt;
}

std::optional<std::string> find_variable(const char* name, bool from_parent) {
    if (from_parent) return parent_variable(name);
    const char* const value = std::getenv(name);
    return value != nullptr ? std::optional<std::string>(value) : std::nullopt;
}

bool has_own_display() noexcept { return std::getenv("DISPLAY") != nullptr; }

// Only what a Vulkan loader needs. Layers are switched off: they would answer in place of the driver.
std::vector<std::string> helper_environment(bool with_display) {
    std::vector<std::string> environment{"PATH=/usr/bin:/bin", "VK_LOADER_LAYERS_DISABLE=~all~"};
    const auto keep = [&environment](const char* name, bool from_parent) {
        if (const auto value = find_variable(name, from_parent)) environment.push_back(std::string(name) + "=" + *value);
    };
    keep("HOME", false);
    if (with_display) {
        for (const char* name : {"XDG_RUNTIME_DIR", "DISPLAY", "XAUTHORITY", "WAYLAND_DISPLAY"}) keep(name, !has_own_display());
    }
    return environment;
}

// Returns 0 or an errno value.
int spawn_helper(const std::string& helper, bool with_display, int output_fd, pid_t& child) {
    SpawnSetup setup;
    posix_spawn_file_actions_addopen(&setup.actions, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&setup.actions, output_fd, 1);
    posix_spawn_file_actions_addopen(&setup.actions, 2, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addclosefrom_np(&setup.actions, 3);  // even what our own parent left open
    sigset_t defaults;
    sigfillset(&defaults);
    posix_spawnattr_setsigdefault(&setup.attributes, &defaults);
    posix_spawnattr_setflags(&setup.attributes, POSIX_SPAWN_SETSIGDEF);

    std::vector<std::string> variables = helper_environment(with_display);
    std::vector<char*> environment;
    for (std::string& variable : variables) environment.push_back(variable.data());
    environment.push_back(nullptr);
    std::string name = helper;
    std::array<char*, 2> arguments{name.data(), nullptr};
    return posix_spawn(&child, helper.c_str(), &setup.actions, &setup.attributes, arguments.data(), environment.data());
}

// Waits until fd has something to say. Returns the reason when it had to give up.
std::string wait_readable(int fd, int cancel_fd, Clock::time_point deadline) {
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        if (left <= 0) return "the driver probe timed out";
        std::array<pollfd, 2> items{{{fd, POLLIN, 0}, {cancel_fd, POLLIN, 0}}};
        if (poll(items.data(), items.size(), static_cast<int>(left)) < 0 && errno != EINTR) return std::strerror(errno);
        if (items[1].revents != 0) return "cancelled";
        if (items[0].revents != 0) return {};
    }
}

// Reads until end of file. Returns the reason when it had to give up.
std::string read_output(int fd, int cancel_fd, Clock::time_point deadline, std::string& output) {
    std::array<char, 4096> chunk{};
    for (;;) {
        if (std::string failure = wait_readable(fd, cancel_fd, deadline); !failure.empty()) return failure;
        const ssize_t count = read(fd, chunk.data(), chunk.size());
        if (count == 0) return {};
        if (count < 0) return std::strerror(errno);
        output.append(chunk.data(), static_cast<size_t>(count));
        if (output.size() > MAX_OUTPUT_BYTES) return "the driver probe printed too much";
    }
}

DriverOffsets run_once(const std::string& helper, bool with_display, std::chrono::milliseconds timeout, int cancel_fd) {
    DriverOffsets result;
    int ends[2] = {-1, -1};
    if (helper.empty() || helper.front() != '/' || pipe2(ends, O_CLOEXEC) != 0) {
        result.error = "cannot start the driver probe";
        return result;
    }
    UniqueFd reader(ends[0]);
    UniqueFd writer(ends[1]);
    pid_t child = -1;
    const int spawn_error = spawn_helper(helper, with_display, writer.get(), child);
    writer.reset();
    if (spawn_error != 0) {
        result.error = "cannot start " + helper + ": " + std::strerror(spawn_error);
        return result;
    }

    std::string output;
    const auto deadline = Clock::now() + timeout;
    const UniqueFd exited(static_cast<int>(syscall(SYS_pidfd_open, child, 0)));  // readable when the child ends
    std::string failure = read_output(reader.get(), cancel_fd, deadline, output);
    // End of output is not the end of the process: a driver may hang while it unloads.
    if (failure.empty()) failure = exited ? wait_readable(exited.get(), cancel_fd, deadline) : std::strerror(EMFILE);
    if (!failure.empty()) kill(child, SIGKILL);  // our own child, not reaped yet
    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {
    }
    if (failure.empty() && (!WIFEXITED(status) || WEXITSTATUS(status) != 0)) failure = "no usable Vulkan driver";
    if (failure.empty() && !parse_driver_offsets(output, result)) failure = "the driver probe printed invalid output";
    result.error = failure;
    return result;
}

} // namespace

std::string driver_probe_path() {
    std::error_code error;
    const auto self = std::filesystem::read_symlink("/proc/self/exe", error);
    return error ? std::string() : (self.parent_path() / "stuttometer-vkprobe").string();
}

DriverOffsets query_driver_offsets(const std::string& helper, std::chrono::milliseconds timeout, int cancel_fd) {
    DriverOffsets result = run_once(helper, false, timeout, cancel_fd);
    if (find_variable("DISPLAY", !has_own_display())) merge_driver_offsets(result, run_once(helper, true, timeout, cancel_fd));
    return result;
}

} // namespace stuttometer::linux_port
