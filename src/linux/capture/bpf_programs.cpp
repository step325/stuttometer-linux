#include "linux/capture/bpf_programs.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string_view>

#include <bpf/bpf.h>
#include <bpf/libbpf.h>

#include "audio.skel.h"
#include "block.skel.h"
#include "frames.skel.h"
#include "irq.skel.h"
#include "memory.skel.h"
#include "present.skel.h"
#include "process.skel.h"
#include "sched.skel.h"

namespace stuttometer::linux_port {

namespace {

struct EmbeddedObject {
    const char* name;
    const void* (*bytes)(size_t*);
};

constexpr std::array<EmbeddedObject, SUBSYSTEM_COUNT> OBJECTS{{
    {"frames", stt_frames::elf_bytes},
    {"process", stt_process::elf_bytes},
    {"audio", stt_audio::elf_bytes},
    {"sched", stt_sched::elf_bytes},
    {"irq", stt_irq::elf_bytes},
    {"block", stt_block::elf_bytes},
    {"memory", stt_memory::elf_bytes},
    {"present", stt_present::elf_bytes},
}};

std::unique_ptr<BpfPrograms> g_instance;

// First warning of libbpf during the current operation: the most specific reason it gives.
std::string g_first_warning;

int collect_warning(libbpf_print_level level, const char* format, va_list args) {
    if (level != LIBBPF_WARN || !g_first_warning.empty()) return 0;
    char line[256];
    std::vsnprintf(line, sizeof(line), format, args);
    g_first_warning = line;
    while (!g_first_warning.empty() && g_first_warning.back() == '\n') g_first_warning.pop_back();
    return 0;
}

std::string describe_failure(int error) {
    std::string text = std::strerror(error < 0 ? -error : error);
    if (!g_first_warning.empty()) text += " (" + g_first_warning + ")";
    return text;
}

const char* program_prefix(stt_api api) noexcept {
    switch (api) {
        case STT_API_VK_PRESENT:
        case STT_API_EGL_SWAP:
        case STT_API_GLX_SWAP: return "present";
        case STT_API_VK_GRAPHICS_PIPELINE:
        case STT_API_VK_COMPUTE_PIPELINE: return "pipeline";
        case STT_API_VK_GET_PROC_ADDR: return "proc_addr";
        case STT_API_KERNEL_PRESENT:  // not a function of the game
        case STT_API_NONE: break;
    }
    return nullptr;
}

bool is_uprobe(const bpf_program* program) noexcept {
    return std::string_view(bpf_program__section_name(program)).find("probe.multi") != std::string_view::npos;
}

} // namespace

const char* subsystem_name(Subsystem subsystem) noexcept {
    return OBJECTS[static_cast<size_t>(subsystem)].name;
}

void LinkDeleter::operator()(bpf_link* link) const noexcept {
    bpf_link__destroy(link);
}

void BpfPrograms::load_instance(uint32_t owner_uid) {
    libbpf_set_print(collect_warning);
    g_instance.reset(new BpfPrograms());
    g_instance->owner_uid_ = owner_uid;
    g_instance->cpu_count_ = libbpf_num_possible_cpus();
    for (size_t i = 0; i < SUBSYSTEM_COUNT; ++i) g_instance->load(static_cast<Subsystem>(i));
}

BpfPrograms* BpfPrograms::instance() noexcept {
    return g_instance.get();
}

BpfPrograms::~BpfPrograms() {
    for (Entry& item : entries_) {
        item.links.clear();
        bpf_object__close(item.object);
    }
}

void BpfPrograms::load(Subsystem subsystem) {
    Entry& item = entry(subsystem);
    g_first_warning.clear();
    size_t size = 0;
    const void* bytes = OBJECTS[static_cast<size_t>(subsystem)].bytes(&size);
    bpf_object* object = bpf_object__open_mem(bytes, size, nullptr);
    int error = object != nullptr ? 0 : -errno;
    if (error == 0 && !share_maps(object)) error = -errno;
    if (error == 0) error = hide_private_maps(object);
    if (error == 0) error = set_owner(object, subsystem);
    if (error == 0) error = bpf_object__load(object);
    if (error != 0) {
        item.error = describe_failure(error);
        bpf_object__close(object);
        return;
    }
    adopt_maps(object);
    item.object = object;
}

bool BpfPrograms::is_loaded(Subsystem subsystem) const noexcept {
    return entry(subsystem).object != nullptr;
}

bool BpfPrograms::is_any_loaded() const noexcept {
    return std::any_of(entries_.begin(), entries_.end(), [](const Entry& item) { return item.object != nullptr; });
}

const std::string& BpfPrograms::last_error(Subsystem subsystem) const noexcept {
    return entry(subsystem).error;
}

bool BpfPrograms::attach(Subsystem subsystem) {
    Entry& item = entry(subsystem);
    if (item.object == nullptr) return false;
    if (!item.links.empty()) return true;
    g_first_warning.clear();
    bpf_program* program = nullptr;
    bpf_object__for_each_program(program, item.object) {
        if (is_uprobe(program)) continue;
        LinkPtr link(bpf_program__attach(program));
        if (!link) {
            item.error = describe_failure(errno);
            item.links.clear();
            return false;
        }
        item.links.push_back(std::move(link));
    }
    return true;
}

void BpfPrograms::detach(Subsystem subsystem) noexcept {
    entry(subsystem).links.clear();
}

LinkPtr BpfPrograms::attach_uprobe(const char* program, int pid, int file_fd, const CallSite& site,
                                   bool is_return) {
    bpf_program* found = bpf_object__find_program_by_name(entry(Subsystem::FRAMES).object, program);
    if (found == nullptr) return nullptr;
    // The checked descriptor, not the path: the file cannot be swapped in between.
    const std::string path = "/proc/self/fd/" + std::to_string(file_fd);
    const unsigned long offset = site.file_offset;
    const __u64 cookie = static_cast<__u64>(site.api) | (site.is_32bit ? STT_COOKIE_32BIT : 0ULL);
    LIBBPF_OPTS(bpf_uprobe_multi_opts, options);
    options.offsets = &offset;
    options.cookies = &cookie;
    options.cnt = 1;
    options.retprobe = is_return;
    return LinkPtr(bpf_program__attach_uprobe_multi(found, pid, path.c_str(), nullptr, &options));
}

CallProbe BpfPrograms::attach_call(int pid, int file_fd, const CallSite& site) {
    const char* prefix = program_prefix(site.api);
    if (pid <= 0 || prefix == nullptr || !is_loaded(Subsystem::FRAMES)) return {};
    g_first_warning.clear();
    CallProbe probe;
    probe.leave = attach_uprobe((std::string(prefix) + "_leave").c_str(), pid, file_fd, site, true);
    if (probe.leave) probe.enter = attach_uprobe((std::string(prefix) + "_enter").c_str(), pid, file_fd, site, false);
    if (!probe) {
        entry(Subsystem::FRAMES).error = describe_failure(errno);
        return {};
    }
    return probe;
}

} // namespace stuttometer::linux_port
