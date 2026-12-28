#include "linux/platform_internal.hpp"

#include <atomic>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <ctime>
#include <fstream>

#include <pwd.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace stuttometer {

namespace {

constexpr int CAP_PERFMON_BIT = 38;
constexpr int CAP_BPF_BIT = 39;
constexpr size_t MAX_PASSWD_ENTRY_BYTES = 1U << 20;

std::atomic<bool> g_tracing_ready{false};

} // namespace

namespace linux_impl {

std::string kernel_release() {
    utsname info{};
    return uname(&info) == 0 ? std::string(info.release) : std::string();
}

void set_tracing_ready(bool ready) noexcept {
    g_tracing_ready.store(ready, std::memory_order_release);
}

bool has_tracing_capabilities(std::istream& status) {
    constexpr std::string_view KEY = "CapEff:";
    std::string line;
    while (std::getline(status, line)) {
        if (line.rfind(KEY, 0) != 0) continue;
        const size_t start = line.find_first_not_of(" \t", KEY.size());
        if (start == std::string::npos) return false;
        uint64_t mask = 0;
        const auto result = std::from_chars(line.data() + start, line.data() + line.size(), mask, 16);
        if (result.ec != std::errc{}) return false;
        const uint64_t required = (1ULL << CAP_PERFMON_BIT) | (1ULL << CAP_BPF_BIT);
        return (mask & required) == required;
    }
    return false;
}

// Linux 6.6 introduced uprobe.multi, which observes the frames. Everything else the capture
// uses is older: CAP_BPF and the ring buffer (5.8), the block_io_start tracepoint (6.5).
bool is_supported_kernel_release(std::string_view release) {
    unsigned major = 0;
    unsigned minor = 0;
    const char* const end = release.data() + release.size();
    const auto first = std::from_chars(release.data(), end, major);
    if (first.ec != std::errc{} || first.ptr == end || *first.ptr != '.') return true;
    if (std::from_chars(first.ptr + 1, end, minor).ec != std::errc{}) return true;
    return major > 6 || (major == 6 && minor >= 6);
}

bool may_miss_threads(std::string_view release) {
    unsigned parts[3] = {};
    const char* at = release.data();
    const char* const end = release.data() + release.size();
    for (unsigned& part : parts) {
        const auto result = std::from_chars(at, end, part);
        if (result.ec != std::errc{}) return false;
        at = result.ptr;
        if (at == end || *at != '.') break;  // "6.9-rc3" has no third number
        ++at;
    }
    const auto [major, minor, patch] = parts;
    if (major != 6) return false;
    return (minor == 6 && patch < 35) || minor == 7 || minor == 8 || (minor == 9 && patch < 5);
}

} // namespace linux_impl

bool is_running_as_admin() {
    if (geteuid() == 0 || g_tracing_ready.load(std::memory_order_acquire)) return true;
    std::ifstream status("/proc/self/status");
    return linux_impl::has_tracing_capabilities(status);
}

// Linux has no privilege to switch on: capabilities are already effective or absent.
bool enable_system_profile_privilege() {
    return is_running_as_admin();
}

// The name comes from the Windows API surface; here it checks the kernel version.
bool is_supported_windows_build() {
    return linux_impl::is_supported_kernel_release(linux_impl::kernel_release());
}

std::string get_os_build_string() {
    const std::string release = linux_impl::kernel_release();
    return release.empty() ? std::string() : "Linux " + linux_impl::sanitize_utf8(release);
}

// CLOCK_MONOTONIC in nanoseconds: the same clock as bpf_ktime_get_ns().
uint64_t get_qpc_frequency() {
    return 1000000000ULL;
}

uint64_t get_current_qpc() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL + static_cast<uint64_t>(ts.tv_nsec);
}

// The invoking user, not "root", when started through sudo: used to redact paths.
std::string get_current_username() {
    const char* sudo_user = std::getenv("SUDO_USER");
    if (sudo_user != nullptr && *sudo_user != '\0') {
        return linux_impl::sanitize_utf8(sudo_user);
    }
    passwd entry{};
    passwd* found = nullptr;
    std::vector<char> buffer(4096);
    int error = 0;
    while ((error = getpwuid_r(getuid(), &entry, buffer.data(), buffer.size(), &found)) == ERANGE &&
           buffer.size() < MAX_PASSWD_ENTRY_BYTES) {
        buffer.resize(buffer.size() * 2);
    }
    return error == 0 && found != nullptr ? linux_impl::sanitize_utf8(found->pw_name) : std::string();
}

} // namespace stuttometer
