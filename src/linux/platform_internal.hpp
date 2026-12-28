#pragma once

// Testable building blocks of the Linux platform layer (not part of the public API).

#include <cstdint>
#include <istream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "stuttometer/privilege_utils.hpp"

#include <sys/types.h>

namespace stuttometer::linux_impl {

// Replaces every byte that is not part of a well formed UTF-8 sequence with U+FFFD:
// nlohmann::json throws on invalid UTF-8.
std::string sanitize_utf8(std::string_view bytes);

// A process name fit for a terminal and for JSON. Any local program chooses its own name, so
// invalid UTF-8 is replaced, control characters (C0, DEL, C1) are dropped and the length is
// limited, without cutting a character. Fixed size: the watcher polls with it.
class CleanName {
public:
    static constexpr size_t MAX_BYTES = 255;  // NAME_MAX, the longest file name
    explicit CleanName(std::string_view raw) noexcept;
    std::string_view view() const noexcept { return {bytes_, size_}; }

private:
    char bytes_[MAX_BYTES];
    size_t size_{0};
};

// True when the CapEff line of a /proc/<pid>/status stream grants CAP_BPF and CAP_PERFMON.
bool has_tracing_capabilities(std::istream& status);

// True for kernel releases that provide every BPF feature the capture needs (6.6+).
bool is_supported_kernel_release(std::string_view release);

// True for the releases whose uprobe.multi observes only the main thread of a process: 6.6.0 to
// 6.6.34 and 6.7.0 to 6.9.4. A distribution may have the fix (46ba0e49b642) under an older number.
bool may_miss_threads(std::string_view release);

// Release of the running kernel, as "uname -r" prints it.
std::string kernel_release();

// Prefers the argv[0] basename (split on '/' and '\') when comm is empty or, having the
// 15 bytes at which the kernel cuts it, is a truncation of it.
// The result points into one of the two arguments.
std::string_view select_process_name(std::string_view comm, std::string_view argv0) noexcept;

struct ProcEntry {
    uint32_t pid{0};
    std::string name;
};

// Name of one process, or an empty string when it cannot be read.
std::string read_process_name(uint32_t pid, const std::string& proc_root = "/proc");

// False for kernel threads, zombies and processes that are gone (no command line at all).
bool is_live_process(uint32_t pid, const std::string& proc_root = "/proc");

// Whether real, effective and saved uid are all owner. No heap allocation. The first takes the
// text of /proc/<pid>/status.
bool has_only_uid(std::string_view status, uid_t owner) noexcept;
bool is_owned_by(uint32_t pid, uid_t owner) noexcept;

// Live user space processes (kernel threads and zombies are skipped).
// Returns false, with an empty list, when the scan failed: see visit_processes.
bool scan_processes(std::vector<ProcEntry>& out, const std::string& proc_root = "/proc");

enum class MatchTier : uint8_t { NONE, EXACT, PREFIX, SUBSTRING };

struct ProcessMatch {
    uint32_t pid{0};
    MatchTier tier{MatchTier::NONE};
};

// Calls visit(pid, argv0, comm, context) for every live user space process, without heap
// allocations: the watcher polls with it. The names are raw bytes, valid during the call.
// Returns false when proc_root cannot be listed or processes cannot be read for lack of
// resources: whatever was visited is then incomplete, and a missing process proves nothing.
using ProcessVisitor = void (*)(uint32_t pid, std::string_view argv0, std::string_view comm, void* context);
bool visit_processes(const char* proc_root, ProcessVisitor visit, void* context);

// Three tier ranking shared by the resolver and the watcher. The lowest key wins.
class ProcessRanker {
public:
    ProcessRanker(std::string_view target, bool exact_only, uint32_t preferred_pid) noexcept;
    void consider(uint32_t pid, std::string_view name) noexcept;
    ProcessMatch best() const noexcept { return best_; }

private:
    std::string_view target_;
    bool exact_only_;
    bool has_exe_;
    uint32_t preferred_pid_;
    ProcessMatch best_{};
    size_t best_length_{0};
};

// The best match among the live processes of this user: another user's process may carry the same
// name and could never be observed. No heap allocation. nullopt when the scan failed.
std::optional<ProcessMatch> find_own_process(std::string_view target, bool exact_only, uint32_t preferred_pid) noexcept;

// The same ranking over a list.
ProcessMatch select_process(const std::vector<ProcEntry>& processes, std::string_view target,
                            bool exact_only, uint32_t preferred_pid);

// Builds the address table from /proc/modules and /proc/kallsyms content.
// Returns an empty table when the kernel hides addresses (unprivileged reader).
std::vector<DriverSymbolResolver::DriverEntry> parse_kernel_modules(std::istream& modules,
                                                                    std::istream& kallsyms);
std::vector<DriverSymbolResolver::DriverEntry> load_kernel_modules();

// Set once root was dropped with the BPF programs loaded: capture then works without capabilities.
void set_tracing_ready(bool ready) noexcept;

} // namespace stuttometer::linux_impl
