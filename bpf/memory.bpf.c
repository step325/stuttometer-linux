// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Memory stalls suffered by the target: major faults, bursts of anonymous
 * fault-in, direct reclaim, direct compaction.
 *
 * A pid can pass to another process, and a target can become a setuid program:
 * like the frame probes, these programs observe the processes of one user only.
 */
#include "stt_common.bpf.h"
#include "stt_owner.bpf.h"

STT_SYSTEM_RING;

#define ANON_GAP_NS   (5ULL * 1000 * 1000)
#define ANON_CHUNK_PG 1024 /* 4 MiB with 4 KiB pages */
#define PAGE_BYTES    4096ULL

struct memory_state {
	__u64 fault_ns;
	__u64 fault_inode;
	__u32 fault_dev;
	bool fault_anon;
	__u64 reclaim_ns;
	__u64 compact_ns;
	__u64 burst_last_ns;
	__u64 burst_spent_ns;
	__s64 burst_pages; /* anonymous RSS when the chunk began */
	__s64 fault_pages; /* the same just before the current fault */
};

struct {
	__uint(type, BPF_MAP_TYPE_TASK_STORAGE);
	__uint(map_flags, BPF_F_NO_PREALLOC);
	__type(key, int);
	__type(value, struct memory_state);
} memory_tasks SEC(".maps");

static __always_inline struct memory_state *target_state(const struct stt_config *cfg, __u64 flags)
{
	struct task_struct *task = bpf_get_current_task_btf();

	if (!cfg || !stt_is_target(cfg, task->tgid) || !stt_is_owned())
		return NULL;
	return bpf_task_storage_get(&memory_tasks, task, NULL, flags);
}

static __always_inline __s64 anonymous_pages(void)
{
	struct task_struct *task = bpf_get_current_task_btf();

	return BPF_CORE_READ(task, mm, rss_stat[MM_ANONPAGES].count);
}

static __always_inline void report(__u16 kind, __u64 now, __u64 start, __u64 a, __u64 b, __u32 c)
{
	struct stt_event *event = STT_RESERVE(stt_system, STT_CNT_SYSTEM_LOST);

	if (!event)
		return;
	stt_fill(event, kind, now, start);
	event->a = a;
	event->b = b;
	event->c = c;
	STT_SUBMIT(event);
}

SEC("fentry/handle_mm_fault")
int BPF_PROG(on_fault_enter, struct vm_area_struct *vma, unsigned long address, unsigned int flags)
{
	struct memory_state *state =
		target_state(stt_get_cfg(), BPF_LOCAL_STORAGE_GET_F_CREATE);
	struct file *file;

	if (!state)
		return 0;
	/* The mapping may be gone by the time the fault returns: read it now. */
	file = vma->vm_file;
	state->fault_anon = !file;
	state->fault_inode = file ? BPF_CORE_READ(file, f_inode, i_ino) : 0;
	state->fault_dev = file ? BPF_CORE_READ(file, f_inode, i_sb, s_dev) : 0;
	state->fault_pages = file ? 0 : anonymous_pages();
	state->fault_ns = bpf_ktime_get_ns();
	return 0;
}

static __always_inline void track_burst(struct memory_state *state, __u64 now, __u64 start)
{
	__s64 pages = anonymous_pages();
	__s64 grown;

	/* Also restart after memory was given back: growth counts from the lowest point. */
	if (!state->burst_last_ns || start - state->burst_last_ns > ANON_GAP_NS ||
	    state->fault_pages < state->burst_pages) {
		state->burst_pages = state->fault_pages;
		state->burst_spent_ns = 0;
	}
	state->burst_last_ns = now;
	state->burst_spent_ns += now - start;
	grown = pages - state->burst_pages;
	if (grown < ANON_CHUNK_PG)
		return;
	/* No address: where a process keeps its memory is not for a report. */
	report(STT_KIND_ANON_GROWTH, now, now - state->burst_spent_ns, 0, (__u64)grown * PAGE_BYTES, 0);
	state->burst_pages = pages;
	state->burst_spent_ns = 0;
}

SEC("fexit/handle_mm_fault")
int BPF_PROG(on_fault_leave, struct vm_area_struct *vma, unsigned long address, unsigned int flags,
	     struct pt_regs *regs, vm_fault_t ret)
{
	const struct stt_config *cfg = stt_get_cfg();
	struct memory_state *state = target_state(cfg, 0);
	__u64 now, start;

	if (!state || !state->fault_ns)
		return 0;
	now = bpf_ktime_get_ns();
	start = state->fault_ns;
	state->fault_ns = 0;
	if (ret & VM_FAULT_MAJOR) {
		if (now - start >= cfg->min_fault_ns)
			report(STT_KIND_MAJOR_FAULT, now, start, state->fault_inode, PAGE_BYTES,
			       state->fault_dev);
	} else if (state->fault_anon) {
		track_burst(state, now, start);
	}
	return 0;
}

SEC("tp_btf/mm_vmscan_direct_reclaim_begin")
int BPF_PROG(on_reclaim_begin)
{
	struct memory_state *state =
		target_state(stt_get_cfg(), BPF_LOCAL_STORAGE_GET_F_CREATE);

	if (state)
		state->reclaim_ns = bpf_ktime_get_ns();
	return 0;
}

SEC("tp_btf/mm_vmscan_direct_reclaim_end")
int BPF_PROG(on_reclaim_end, unsigned long reclaimed)
{
	const struct stt_config *cfg = stt_get_cfg();
	struct memory_state *state = target_state(cfg, 0);
	__u64 now = bpf_ktime_get_ns();

	if (!state || !state->reclaim_ns)
		return 0;
	if (now - state->reclaim_ns >= cfg->min_stall_ns)
		report(STT_KIND_RECLAIM, now, state->reclaim_ns, 0, reclaimed * PAGE_BYTES, 0);
	state->reclaim_ns = 0;
	return 0;
}

SEC("fentry/try_to_compact_pages")
int BPF_PROG(on_compact_enter)
{
	struct memory_state *state =
		target_state(stt_get_cfg(), BPF_LOCAL_STORAGE_GET_F_CREATE);

	if (state)
		state->compact_ns = bpf_ktime_get_ns();
	return 0;
}

SEC("fexit/try_to_compact_pages")
int BPF_PROG(on_compact_leave, gfp_t gfp_mask, unsigned int order)
{
	const struct stt_config *cfg = stt_get_cfg();
	struct memory_state *state = target_state(cfg, 0);
	__u64 now = bpf_ktime_get_ns();

	if (!state || !state->compact_ns)
		return 0;
	if (now - state->compact_ns >= cfg->min_stall_ns)
		report(STT_KIND_COMPACT, now, state->compact_ns, 0,
		       PAGE_BYTES << (order & 31), order);
	state->compact_ns = 0;
	return 0;
}

char LICENSE[] SEC("license") = "GPL";
