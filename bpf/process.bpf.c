// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Process lifecycle: a hint that attaches to the game before the next /proc poll.
 *
 * Any process can start, rename itself or exit as fast as it likes. So these events have
 * their own ring, only the user's processes with the wanted name are reported, and never
 * more than BUDGET in WINDOW_NS. A lost hint costs one poll interval.
 */
#include "stt_owner.bpf.h"

STT_PROCESS_RING;

#define WINDOW_NS 100000000ULL
#define BUDGET    256

struct budget {
	__u64 window;
	__u64 used;
};

struct {
	__uint(type, BPF_MAP_TYPE_ARRAY);
	__uint(max_entries, 1);
	__type(key, __u32);
	__type(value, struct budget);
} process_budget SEC(".maps");

static __always_inline bool take_budget(__u64 now)
{
	__u32 zero = 0;
	__u64 window = now / WINDOW_NS;
	struct budget *budget = bpf_map_lookup_elem(&process_budget, &zero);

	if (!budget)
		return false;
	/* Two CPUs may both open a window: the limit is approximate. */
	if (budget->window != window) {
		budget->window = window;
		budget->used = 0;
	}
	return __sync_fetch_and_add(&budget->used, 1) < BUDGET;
}

static __always_inline bool has_wanted_name(const struct stt_config *cfg, const char *comm)
{
	char name[STT_NAME_LEN] = {};

	if (!cfg->wanted_length || bpf_probe_read_kernel_str(name, sizeof(name), comm) < 0)
		return false;
	for (__u32 i = 0; i < STT_NAME_LEN && i < cfg->wanted_length; i++) {
		char c = name[i];

		if (c >= 'A' && c <= 'Z')
			c += 'a' - 'A';
		if (c != cfg->wanted_name[i])
			return false;
	}
	return true;
}

static __always_inline int report_task(__u16 kind, struct task_struct *task, const char *comm)
{
	__u64 now = bpf_ktime_get_ns();
	struct stt_event *event = bpf_ringbuf_reserve(&stt_process, sizeof(*event), 0);

	if (!event)
		return 0;
	stt_fill(event, kind, now, now);
	event->pid = task->tgid;
	event->tid = task->pid;
	if (comm)
		bpf_probe_read_kernel_str(event->name, sizeof(event->name), comm);
	STT_SUBMIT(event);
	return 0;
}

static __always_inline int report_start(__u16 kind, struct task_struct *task, const char *comm)
{
	const struct stt_config *cfg = stt_get_cfg();

	/* Once the game is known, new processes do not matter. */
	if (!cfg || (cfg->target_tgid && cfg->target_tgid != STT_NO_PROCESS))
		return 0;
	if (cfg->target_tgid == STT_NO_PROCESS && !has_wanted_name(cfg, comm))
		return 0;
	if (!stt_is_owned() || !take_budget(bpf_ktime_get_ns()))
		return 0;
	return report_task(kind, task, comm);
}

SEC("tp_btf/sched_process_exec")
int BPF_PROG(on_exec, struct task_struct *task)
{
	return report_start(STT_KIND_PROC_EXEC, task, task->comm);
}

SEC("tp_btf/task_rename")
int BPF_PROG(on_rename, struct task_struct *task, const char *comm)
{
	/* Wine renames the process to the Windows executable after exec. */
	return task->pid == task->tgid ? report_start(STT_KIND_PROC_RENAME, task, comm) : 0;
}

/*
 * The tracepoint has a "group_dead" argument on newer kernels only, and a program that names it is
 * refused by the others. The counter behind it is everywhere, and is already lowered at this point.
 * When the last two threads end together both may read zero: the event is then sent twice.
 */
SEC("tp_btf/sched_process_exit")
int BPF_PROG(on_exit, struct task_struct *task)
{
	const struct stt_config *cfg = stt_get_cfg();

	if (!cfg || BPF_CORE_READ(task, signal, live.counter) != 0)
		return 0;
	if (cfg->target_tgid != (__u32)task->tgid &&
	    (cfg->target_tgid || !stt_is_owned() || !take_budget(bpf_ktime_get_ns())))
		return 0;
	return report_task(STT_KIND_PROC_EXIT, task, NULL);
}

char LICENSE[] SEC("license") = "GPL";
