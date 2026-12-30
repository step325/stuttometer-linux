// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Off-CPU time of the target's threads, split into sleep and runqueue wait.
 * One event per resumption that lasted at least min_sched_ns.
 */
#include "stt_common.bpf.h"

STT_SYSTEM_RING;

struct off_cpu {
	__u64 out_ns;
	__u64 wake_ns;
	__u32 next_tid; /* who took the CPU */
	__u32 next_pid;
	__u32 generation; /* of the filter: older entries missed what came in between */
	bool voluntary;
	bool iowait;
	bool must_report;
};

struct {
	__uint(type, BPF_MAP_TYPE_HASH);
	__uint(max_entries, 65536);
	__type(key, __u32);
	__type(value, struct off_cpu);
} off_threads SEC(".maps");

static __always_inline void switch_out(const struct stt_config *cfg, struct task_struct *prev,
				       struct task_struct *next, bool voluntary, __u64 now)
{
	/*
	 * in_iowait is a single bit whose place differs between kernels. A plain read would look for it
	 * where the kernel of the build has it: the loader corrects the byte, not the bit.
	 */
	struct off_cpu state = {
		.out_ns = now,
		.next_tid = next->pid,
		.next_pid = next->tgid,
		.generation = cfg->generation,
		.voluntary = voluntary,
		.iowait = voluntary && BPF_CORE_READ_BITFIELD(prev, in_iowait),
	};
	__u32 tid = prev->pid;

	if (bpf_map_update_elem(&off_threads, &tid, &state, BPF_ANY))
		stt_count(STT_CNT_MAP_FULL);
}

static __always_inline void switch_in(const struct stt_config *cfg, struct task_struct *prev,
				      struct task_struct *next, bool prev_voluntary, __u64 now)
{
	/* Read into scalars first: the verifier rejects a load through either of two pointers. */
	__u32 tid = next->pid, prev_tid = prev->pid, prev_pid = prev->tgid;
	struct off_cpu *state = bpf_map_lookup_elem(&off_threads, &tid);
	struct off_cpu *prev_state;
	struct stt_event *event;
	__u64 runqueue_ns, min_ns;

	if (!state)
		return;
	if (state->generation != cfg->generation)
		goto done;
	min_ns = state->iowait ? cfg->min_iowait_ns : cfg->min_sched_ns;
	if (now - state->out_ns < min_ns && !state->must_report)
		goto done;
	if (!state->voluntary)
		runqueue_ns = now - state->out_ns;
	else
		runqueue_ns = state->wake_ns ? now - state->wake_ns : 0;

	event = STT_RESERVE(stt_system, STT_CNT_SYSTEM_LOST);
	if (!event)
		goto done;
	stt_fill(event, STT_KIND_SCHED_IN, now, state->out_ns);
	event->pid = next->tgid;
	event->tid = tid;
	event->a = event->dur_ns;
	event->b = runqueue_ns;
	/* An idle CPU picked the thread up: name whoever displaced it instead. */
	event->c = prev_tid;
	event->d = prev_pid;
	if (!prev_tid) {
		event->c = state->next_tid;
		event->d = state->next_pid;
	}
	if (state->voluntary)
		event->flags |= STT_F_VOLUNTARY;
	if (state->iowait)
		event->flags |= STT_F_IOWAIT;
	if (prev_voluntary || !prev_tid) {
		event->flags |= STT_F_PREV_BLOCKED;
	} else {
		/* This event says prev was preempted: its own resumption must follow. */
		prev_state = bpf_map_lookup_elem(&off_threads, &prev_tid);
		if (prev_state)
			prev_state->must_report = true;
	}
	STT_SUBMIT(event);
done:
	bpf_map_delete_elem(&off_threads, &tid);
}

SEC("tp_btf/sched_switch")
int BPF_PROG(on_sched_switch, bool preempt, struct task_struct *prev, struct task_struct *next,
	     unsigned int prev_state)
{
	const struct stt_config *cfg = stt_get_cfg();
	bool voluntary = !preempt && prev_state != 0;
	bool in, out;
	__u64 now;

	if (!cfg)
		return 0;
	out = stt_is_target(cfg, prev->tgid);
	in = stt_is_target(cfg, next->tgid);
	if (!out && !in)
		return 0;
	now = bpf_ktime_get_ns();
	/*
	 * The last switch of a dying thread comes after on_thread_exit: an entry made here would
	 * stay for ever. exit_state is a field that the loader finds by name; TASK_DEAD is a macro
	 * whose value BTF does not record.
	 */
	if (out && !prev->exit_state)
		switch_out(cfg, prev, next, voluntary, now);
	if (in)
		switch_in(cfg, prev, next, voluntary, now);
	return 0;
}

static __always_inline int mark_wakeup(struct task_struct *task)
{
	const struct stt_config *cfg = stt_get_cfg();
	struct off_cpu *state;
	__u32 tid;

	if (!cfg || !stt_is_target(cfg, task->tgid))
		return 0;
	tid = task->pid;
	state = bpf_map_lookup_elem(&off_threads, &tid);
	if (state && !state->wake_ns)
		state->wake_ns = bpf_ktime_get_ns();
	return 0;
}

SEC("tp_btf/sched_wakeup")
int BPF_PROG(on_sched_wakeup, struct task_struct *task)
{
	return mark_wakeup(task);
}

SEC("tp_btf/sched_process_exit")
int BPF_PROG(on_thread_exit, struct task_struct *task)
{
	__u32 tid = task->pid;

	bpf_map_delete_elem(&off_threads, &tid);
	return 0;
}

char LICENSE[] SEC("license") = "GPL";
