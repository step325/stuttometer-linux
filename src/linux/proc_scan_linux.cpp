// /proc process enumeration.
#include "linux/platform_internal.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <memory>
#include <optional>

#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

namespace stuttometer::linux_impl {

namespace {

constexpr size_t MAX_PROC_FIELD_BYTES = 8192;
constexpr size_t MAX_COMM_BYTES = 15;  // TASK_COMM_LEN without the terminator

// First field (up to delimiter) of a /proc file, bounded.
std::string read_field(const std::string& path, char delimiter) {
    std::ifstream in(path, std::ios::binary);
    std::string out;
    char ch = 0;
    while (out.size() < MAX_PROC_FIELD_BYTES && in.get(ch) && ch != delimiter) {
        out.push_back(ch);
    }
    return out;
}

struct DirCloser {
    void operator()(DIR* dir) const noexcept { closedir(dir); }
};

// Errors about one process: it has ended, or it is hidden from this user.
bool is_process_unavailable(int error) noexcept {
    return error == ENOENT || error == ESRCH || error == EACCES || error == EPERM;
}

// Start of /proc/<pid>/<leaf>, read into the caller's buffer. Empty for an unavailable process,
// nullopt when the failure is ours (no descriptor or memory left) and says nothing about it.
template <size_t N>
std::optional<std::string_view> read_leaf(int proc_fd, uint32_t pid, const char* leaf, char (&buffer)[N],
                                          const char* prefix = "") noexcept {
    char path[40];
    std::snprintf(path, sizeof(path), "%s%u/%s", prefix, pid, leaf);
    const int fd = openat(proc_fd, path, O_RDONLY | O_CLOEXEC);
    const ssize_t length = fd < 0 ? -1 : read(fd, buffer, N);
    const int error = errno;
    if (fd >= 0) close(fd);
    if (length >= 0) return std::string_view(buffer, static_cast<size_t>(length));
    if (is_process_unavailable(error)) return std::string_view();
    return std::nullopt;
}

std::string_view first_field(std::string_view bytes, char delimiter) noexcept {
    return bytes.substr(0, bytes.find(delimiter));
}

// "Game.exe", in any case: a Windows program under Wine or Proton.
bool is_windows_program(std::string_view base) noexcept {
    constexpr std::string_view suffix = ".exe";
    if (base.size() <= suffix.size()) return false;
    const std::string_view tail = base.substr(base.size() - suffix.size());
    return std::equal(tail.begin(), tail.end(), suffix.begin(),
                      [](char a, char b) { return (a >= 'A' && a <= 'Z' ? a + 32 : a) == b; });
}

} // namespace

std::string_view select_process_name(std::string_view comm, std::string_view argv0) noexcept {
    // Wine and Proton games carry a Windows path in argv[0].
    const size_t slash = argv0.find_last_of("/\\");
    const std::string_view base = slash == std::string_view::npos ? argv0 : argv0.substr(slash + 1);
    // A game that names its main thread replaces comm ("Unity Main Thre"): the program name is what the user knows.
    if (comm.empty() || is_windows_program(base)) return base;
    return comm.size() == MAX_COMM_BYTES && base.substr(0, comm.size()) == comm ? base : comm;
}

std::string read_process_name(uint32_t pid, const std::string& proc_root) {
    const std::string dir = proc_root + "/" + std::to_string(pid);
    const std::string argv0 = read_field(dir + "/cmdline", '\0');
    const std::string comm = read_field(dir + "/comm", '\n');
    return std::string(CleanName(select_process_name(comm, argv0)).view());
}

bool is_live_process(uint32_t pid, const std::string& proc_root) {
    std::ifstream cmdline(proc_root + "/" + std::to_string(pid) + "/cmdline", std::ios::binary);
    return cmdline.peek() != std::ifstream::traits_type::eof();
}

bool has_only_uid(std::string_view status, uid_t owner) noexcept {
    constexpr std::string_view LABEL = "\nUid:";
    const size_t at = status.find(LABEL);
    if (at == std::string_view::npos) return false;
    const char* cursor = status.data() + at + LABEL.size();
    const char* const end = status.data() + status.size();
    for (int field = 0; field < 3; ++field) {
        if (cursor == end || *cursor != '\t') return false;
        uid_t uid = 0;
        const auto parsed = std::from_chars(cursor + 1, end, uid);
        if (parsed.ec != std::errc{} || uid != owner) return false;
        cursor = parsed.ptr;
    }
    return true;
}

bool is_owned_by(uint32_t pid, uid_t owner) noexcept {
    char buffer[1024];  // the line is among the first ten
    const auto status = read_leaf(AT_FDCWD, pid, "status", buffer, "/proc/");
    return status && has_only_uid(*status, owner);
}

bool visit_processes(const char* proc_root, ProcessVisitor visit, void* context) {
    const std::unique_ptr<DIR, DirCloser> dir(opendir(proc_root));
    if (!dir) return false;
    char cmdline_buffer[MAX_PROC_FIELD_BYTES];
    char comm_buffer[64];
    while (true) {
        errno = 0;
        const dirent* const entry = readdir(dir.get());
        if (entry == nullptr) return errno == 0;
        const std::string_view leaf = entry->d_name;
        uint32_t pid = 0;
        const auto parsed = std::from_chars(leaf.data(), leaf.data() + leaf.size(), pid);
        if (parsed.ec != std::errc{} || parsed.ptr != leaf.data() + leaf.size() || pid == 0) continue;

        const auto cmdline = read_leaf(dirfd(dir.get()), pid, "cmdline", cmdline_buffer);
        if (!cmdline) return false;
        // No command line: a kernel thread, a zombie or a process already gone.
        if (cmdline->empty()) continue;
        const auto comm = read_leaf(dirfd(dir.get()), pid, "comm", comm_buffer);
        if (!comm) return false;
        visit(pid, first_field(*cmdline, '\0'), first_field(*comm, '\n'), context);
    }
}

bool scan_processes(std::vector<ProcEntry>& out, const std::string& proc_root) {
    out.clear();
    const bool complete = visit_processes(proc_root.c_str(), [](uint32_t pid, std::string_view argv0, std::string_view comm, void* list) {
        const CleanName name(select_process_name(comm, argv0));
        if (!name.view().empty()) static_cast<std::vector<ProcEntry>*>(list)->push_back({pid, std::string(name.view())});
    }, &out);
    if (!complete) out.clear();
    return complete;
}

} // namespace stuttometer::linux_impl
