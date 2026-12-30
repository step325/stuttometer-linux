#pragma once

// Owns the BPF objects embedded in the binary. Loading needs root and happens once, before
// the privilege drop; attaching works afterwards through the program descriptors.

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <linux/types.h>

#include "stt_abi.h"

struct bpf_link;
struct bpf_object;

namespace stuttometer::linux_port {

enum class Subsystem : uint8_t { FRAMES, PROCESS, AUDIO, SCHED, IRQ, BLOCK, MEMORY, PRESENT };
inline constexpr size_t SUBSYSTEM_COUNT = 8;

const char* subsystem_name(Subsystem subsystem) noexcept;

struct LinkDeleter {
    void operator()(bpf_link* link) const noexcept;
};
using LinkPtr = std::unique_ptr<bpf_link, LinkDeleter>;

// Entry and return probe on one function. The entry probe goes first on destruction.
struct CallProbe {
    LinkPtr leave;
    LinkPtr enter;
    explicit operator bool() const noexcept { return leave && enter; }
};

struct CallSite {
    uint64_t file_offset{0};
    stt_api api{STT_API_NONE};
    bool is_32bit{false};
};

class BpfPrograms {
public:
    // Loads every object it can; a missing one only disables its subsystem. Call once, as root.
    // Uprobes and process events are limited to the processes of owner, inside the kernel.
    static void load_instance(uint32_t owner_uid);
    // Null before load_instance().
    static BpfPrograms* instance() noexcept;

    ~BpfPrograms();
    BpfPrograms(const BpfPrograms&) = delete;
    BpfPrograms& operator=(const BpfPrograms&) = delete;

    bool is_loaded(Subsystem subsystem) const noexcept;
    bool is_any_loaded() const noexcept;
    // Why a subsystem could not be loaded or attached; empty when nothing failed.
    const std::string& last_error(Subsystem subsystem) const noexcept;

    // Attaches the tracepoints and fentry hooks of a subsystem, all or none.
    bool attach(Subsystem subsystem);
    void detach(Subsystem subsystem) noexcept;

    // One process only: a pid that is not positive would mean itself or every process, and is refused.
    // file_fd stays owned by the caller. TargetBinder is the only caller: it checks for anti-cheats.
    CallProbe attach_call(int pid, int file_fd, const CallSite& site);

    // Name of a table of the programs that this process could read, or empty. None may exist.
    std::string find_readable_private_map() const;

    bool write_config(const stt_config& config) noexcept;
    uint64_t read_counter(stt_counter counter) const noexcept;
    int frames_ring_fd() const noexcept { return shared_fds_[FRAMES_RING]; }
    int system_ring_fd() const noexcept { return shared_fds_[SYSTEM_RING]; }
    int process_ring_fd() const noexcept { return shared_fds_[PROCESS_RING]; }  // -1 when not loaded

private:
    enum SharedMap : uint8_t { CONFIG, COUNTERS, FRAMES_RING, SYSTEM_RING, PROCESS_RING, SHARED_MAP_COUNT };

    struct Entry {
        bpf_object* object{nullptr};
        std::vector<LinkPtr> links;
        std::string error;
    };

    BpfPrograms() = default;
    void load(Subsystem subsystem);
    bool share_maps(bpf_object* object) const;
    int set_owner(bpf_object* object, Subsystem subsystem) const;
    static int hide_private_maps(bpf_object* object) noexcept;
    void adopt_maps(const bpf_object* object) noexcept;
    LinkPtr attach_uprobe(const char* program, int pid, int file_fd, const CallSite& site, bool is_return);
    Entry& entry(Subsystem subsystem) noexcept { return entries_[static_cast<size_t>(subsystem)]; }
    const Entry& entry(Subsystem subsystem) const noexcept { return entries_[static_cast<size_t>(subsystem)]; }

    std::array<Entry, SUBSYSTEM_COUNT> entries_{};
    std::array<int, SHARED_MAP_COUNT> shared_fds_{-1, -1, -1, -1, -1};
    int cpu_count_{0};
    uint32_t owner_uid_{UINT32_MAX};
};

} // namespace stuttometer::linux_port
