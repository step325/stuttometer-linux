// The tables of the BPF programs, seen from user space: which are shared between the objects,
// which are configured before loading, and which this process must not read.
#include "linux/capture/bpf_programs.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <string_view>

#include <bpf/bpf.h>
#include <bpf/libbpf.h>

#include "frames.skel.h"
#include "memory.skel.h"
#include "present.skel.h"
#include "process.skel.h"

namespace stuttometer::linux_port {

namespace {

constexpr std::array<const char*, 5> SHARED_MAP_NAMES{"stt_cfg", "stt_counters", "stt_frames", "stt_system",
                                                      "stt_process"};

// Tables that only the programs use. They may hold kernel addresses.
bool is_private(const bpf_map* map) noexcept {
    const std::string_view name = bpf_map__name(map);
    const bool shared = std::any_of(SHARED_MAP_NAMES.begin(), SHARED_MAP_NAMES.end(),
                                    [name](const char* other) { return name == other; });
    // Task storage takes no access flags; it holds counters and can be read only through a pidfd.
    return !shared && !bpf_map__is_internal(map) && bpf_map__type(map) != BPF_MAP_TYPE_TASK_STORAGE;
}

} // namespace

bool BpfPrograms::share_maps(bpf_object* object) const {
    for (size_t i = 0; i < SHARED_MAP_COUNT; ++i) {
        bpf_map* map = bpf_object__find_map_by_name(object, SHARED_MAP_NAMES[i]);
        if (map != nullptr && shared_fds_[i] >= 0 && bpf_map__reuse_fd(map, shared_fds_[i]) != 0) return false;
    }
    return true;
}

void BpfPrograms::adopt_maps(const bpf_object* object) noexcept {
    for (size_t i = 0; i < SHARED_MAP_COUNT; ++i) {
        const bpf_map* map = bpf_object__find_map_by_name(object, SHARED_MAP_NAMES[i]);
        if (map != nullptr && shared_fds_[i] < 0) shared_fds_[i] = bpf_map__fd(map);
    }
}

// Read-only for everyone once the object is loaded.
int BpfPrograms::set_owner(bpf_object* object, Subsystem subsystem) const {
    size_t offset = 0;
    if (subsystem == Subsystem::FRAMES) {
        offset = offsetof(stt_frames::stt_frames__rodata, stt_owner_uid);
    } else if (subsystem == Subsystem::PROCESS) {
        offset = offsetof(stt_process::stt_process__rodata, stt_owner_uid);
    } else if (subsystem == Subsystem::MEMORY) {
        offset = offsetof(stt_memory::stt_memory__rodata, stt_owner_uid);
    } else if (subsystem == Subsystem::PRESENT) {
        offset = offsetof(stt_present::stt_present__rodata, stt_owner_uid);
    } else {
        return 0;
    }
    size_t size = 0;
    void* constants = bpf_map__initial_value(bpf_object__find_map_by_name(object, ".rodata"), &size);
    if (constants == nullptr || offset + sizeof(owner_uid_) > size) return -EINVAL;
    std::memcpy(static_cast<char*>(constants) + offset, &owner_uid_, sizeof(owner_uid_));
    return 0;
}

// Descriptors without read access: neither this process nor one that takes it over can list them.
int BpfPrograms::hide_private_maps(bpf_object* object) noexcept {
    bpf_map* map = nullptr;
    bpf_object__for_each_map(map, object) {
        if (!is_private(map)) continue;
        if (const int error = bpf_map__set_map_flags(map, bpf_map__map_flags(map) | BPF_F_WRONLY)) return error;
    }
    return 0;
}

std::string BpfPrograms::find_readable_private_map() const {
    char first[64];
    for (const Entry& item : entries_) {
        const bpf_map* map = nullptr;
        if (item.object == nullptr) continue;
        bpf_object__for_each_map(map, item.object) {
            if (!is_private(map)) continue;
            if (bpf_map__key_size(map) > sizeof(first)) return bpf_map__name(map);
            if (bpf_map_get_next_key(bpf_map__fd(map), nullptr, first) != -EPERM) return bpf_map__name(map);
        }
    }
    return {};
}

bool BpfPrograms::write_config(const stt_config& config) noexcept {
    const __u32 zero = 0;
    return shared_fds_[CONFIG] >= 0 && bpf_map_update_elem(shared_fds_[CONFIG], &zero, &config, BPF_ANY) == 0;
}

uint64_t BpfPrograms::read_counter(stt_counter counter) const noexcept {
    if (shared_fds_[COUNTERS] < 0 || cpu_count_ <= 0) return 0;
    try {
        std::vector<uint64_t> per_cpu(static_cast<size_t>(cpu_count_));
        const __u32 key = counter;
        if (bpf_map_lookup_elem(shared_fds_[COUNTERS], &key, per_cpu.data()) != 0) return 0;
        uint64_t total = 0;
        for (const uint64_t value : per_cpu) total += value;
        return total;
    } catch (...) {
        return 0;
    }
}

} // namespace stuttometer::linux_port
