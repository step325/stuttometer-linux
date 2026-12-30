// The compiled BPF objects may only observe: this fails when a program starts to use a helper
// outside the list below. No existing test reads BPF objects.
#include "test_common.hpp"

#include <cstring>
#include <map>
#include <set>
#include <string>

#include <bpf/libbpf.h>
#include <linux/bpf.h>

#include "linux/capture/ring_consumer.hpp"
#include "stt_abi.h"

using namespace stuttometer::linux_port;

#ifndef STT_BPF_DIR
#error "STT_BPF_DIR must point to the compiled objects"
#endif

// Reading, time, own maps, own ring buffer. Nothing that writes to a process, changes a
// return value, sends a signal, prints to the shared trace pipe or touches packets.
static const std::set<int> ALLOWED_HELPERS{
    BPF_FUNC_map_lookup_elem,       BPF_FUNC_map_update_elem,       BPF_FUNC_map_delete_elem,
    BPF_FUNC_ktime_get_ns,          BPF_FUNC_get_current_pid_tgid,  BPF_FUNC_get_smp_processor_id,
    BPF_FUNC_get_current_task_btf,  BPF_FUNC_get_attach_cookie,     BPF_FUNC_probe_read_kernel,
    BPF_FUNC_probe_read_kernel_str, BPF_FUNC_probe_read_user,       BPF_FUNC_probe_read_user_str,
    BPF_FUNC_ringbuf_reserve,       BPF_FUNC_ringbuf_submit,        BPF_FUNC_task_storage_get,
    BPF_FUNC_strncmp,
};

static const std::map<std::string, std::set<std::string>> EXPECTED_PROGRAMS{
    {"frames", {"present_enter", "present_leave", "pipeline_enter", "pipeline_leave", "proc_addr_enter", "proc_addr_leave"}},
    {"process", {"on_exec", "on_rename", "on_exit"}},
    {"audio", {"on_pcm_xrun"}},
    {"present", {"on_drm_ioctl"}},
    {"sched", {"on_sched_switch", "on_sched_wakeup", "on_thread_exit"}},
    {"irq", {"on_softirq_entry", "on_softirq_exit", "on_hardirq_entry", "on_hardirq_exit"}},
    {"block", {"on_io_start", "on_rq_issue", "on_rq_merge", "on_rq_complete"}},
    {"memory", {"on_fault_enter", "on_fault_leave", "on_reclaim_begin", "on_reclaim_end", "on_compact_enter", "on_compact_leave"}},
};

// Programs that read values from a process, or that any process can trigger at will.
static void check_owner_constant(const bpf_object* object, const std::string& file) {
    const bpf_map* constants = bpf_object__find_map_by_name(object, ".rodata");
    size_t size = 0;
    const void* initial = constants != nullptr ? bpf_map__initial_value(constants, &size) : nullptr;
    STUTTO_ASSERT_MSG(initial != nullptr && size >= sizeof(__u32), file);
    __u32 owner = 0;
    std::memcpy(&owner, initial, sizeof(owner));
    STUTTO_ASSERT_MSG(owner == STT_NO_PROCESS, file + " must observe nobody until an owner is set");
}

static bool is_observing_section(std::string_view section) {
    for (const std::string_view prefix : {"tp_btf/", "fentry/", "fexit/", "uprobe.multi", "uretprobe.multi"}) {
        if (section.starts_with(prefix)) return true;
    }
    return false;
}

static void check_program(const bpf_program* program, std::set<int>& used) {
    const std::string name = bpf_program__name(program);
    STUTTO_ASSERT_MSG(is_observing_section(bpf_program__section_name(program)), name);
    const bpf_insn* code = bpf_program__insns(program);
    for (size_t i = 0; i < bpf_program__insn_cnt(program); ++i) {
        if (code[i].code != (BPF_JMP | BPF_CALL)) continue;
        STUTTO_ASSERT_MSG(code[i].src_reg != BPF_PSEUDO_KFUNC_CALL, name + " calls a kernel function");
        if (code[i].src_reg == BPF_PSEUDO_CALL) continue;  // a subprogram of the same object
        STUTTO_ASSERT_MSG(ALLOWED_HELPERS.contains(code[i].imm), name + " uses helper " + std::to_string(code[i].imm));
        used.insert(code[i].imm);
    }
}

static void test_objects() {
    std::set<int> used;
    for (const auto& [file, expected] : EXPECTED_PROGRAMS) {
        const std::string path = std::string(STT_BPF_DIR) + "/" + file + ".bpf.o";
        bpf_object* object = bpf_object__open_file(path.c_str(), nullptr);
        STUTTO_ASSERT_MSG(object != nullptr, path);
        std::set<std::string> names;
        const bpf_program* program = nullptr;
        while ((program = bpf_object__next_program(object, const_cast<bpf_program*>(program))) != nullptr) {
            names.insert(bpf_program__name(program));
            check_program(program, used);
        }
        STUTTO_ASSERT_MSG(names == expected, file);
        if (file == "frames" || file == "process" || file == "memory" || file == "present") check_owner_constant(object, file);
        for (const char* shared : {"stt_cfg", "stt_counters"}) {
            // The irq object needs both, the audio and process objects have no use for the filter.
            const bpf_map* map = bpf_object__find_map_by_name(object, shared);
            STUTTO_ASSERT_MSG(map == nullptr || bpf_map__key_size(map) == sizeof(__u32), file);
        }
        bpf_object__close(object);
    }
    STUTTO_ASSERT_MSG(used == ALLOWED_HELPERS, "the list allows a helper that nothing uses");
}

// The ring hands over whatever was reserved: only a whole event may reach the translators.
static void test_event_size() {
    int seen = 0;
    const RingConsumer::Handler handler{
        [](void* context, const stt_event& event) noexcept { *static_cast<int*>(context) += event.pid == 7 ? 1 : 100; },
        [](void*, uint64_t) noexcept {}, &seen};
    alignas(stt_event) unsigned char bytes[2 * sizeof(stt_event)]{};
    stt_event event{};
    event.pid = 7;
    std::memcpy(bytes, &event, sizeof(event));
    for (size_t size = 0; size <= sizeof(bytes); ++size) dispatch_event(handler, bytes, size);
    STUTTO_ASSERT(seen == 1);
}

int main() {
    std::cout << "=== Stuttometer Linux BPF object tests ===\n";
    try {
        test_objects();
        test_event_size();
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        return 1;
    }
    std::cout << "All tests PASSED.\n";
    return 0;
}
