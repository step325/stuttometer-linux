// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Block requests, from submission to completion. Every request of the target
 * is reported (the correlator counts bursts); others only when slow.
 */
#include "stt_common.bpf.h"

STT_SYSTEM_RING;

struct request_state {
	__u64 start_ns;
	__u32 pid;
	__u32 tid;
};

struct {
	__uint(type, BPF_MAP_TYPE_HASH);
	__uint(max_entries, 16384);
	__type(key, __u64);
	__type(value, struct request_state);
} requests SEC(".maps");

#define STT_EEXIST 17

static __always_inline int start_request(struct request *rq, __u64 flags)
{
	__u64 id = bpf_get_current_pid_tgid(), key = (__u64)rq;
	struct request_state state = {
		.start_ns = bpf_ktime_get_ns(),
		.pid = id >> 32,
		.tid = (__u32)id,
	};
	long error = bpf_map_update_elem(&requests, &key, &state, flags);

	if (error && error != -STT_EEXIST)
		stt_count(STT_CNT_MAP_FULL);
	return 0;
}

/* Request structures are reused: whatever an older request left here is replaced. */
SEC("tp_btf/block_io_start")
int BPF_PROG(on_io_start, struct request *rq)
{
	return start_request(rq, BPF_ANY);
}

/* NOEXIST: the submitter wins over the worker that issues the request later. */
SEC("tp_btf/block_rq_issue")
int BPF_PROG(on_rq_issue, struct request *rq)
{
	return start_request(rq, BPF_NOEXIST);
}

/* This request was absorbed by its neighbour: it will never complete. */
SEC("tp_btf/block_rq_merge")
int BPF_PROG(on_rq_merge, struct request *rq)
{
	__u64 key = (__u64)rq;

	bpf_map_delete_elem(&requests, &key);
	return 0;
}

SEC("tp_btf/block_rq_complete")
int BPF_PROG(on_rq_complete, struct request *rq, blk_status_t error, unsigned int nr_bytes)
{
	const struct stt_config *cfg = stt_get_cfg();
	__u64 key = (__u64)rq, now = bpf_ktime_get_ns();
	struct request_state *found, state;
	struct stt_event *event;
	bool is_target;
	__u32 op;

	found = bpf_map_lookup_elem(&requests, &key);
	if (!found)
		return 0;
	state = *found;
	bpf_map_delete_elem(&requests, &key);
	if (!cfg || state.pid == cfg->self_tgid)
		return 0;
	/* Without a target nobody is exempt, not even the idle task, whose pid is 0 as well. */
	is_target = cfg->target_tgid && state.pid == cfg->target_tgid;
	if (!is_target && now - state.start_ns < cfg->min_block_ns)
		return 0;
	op = rq->cmd_flags & 0xff;
	event = STT_RESERVE(stt_system, STT_CNT_SYSTEM_LOST);
	if (!event)
		return 0;
	stt_fill(event, STT_KIND_BLOCK_IO, now, state.start_ns);
	event->pid = state.pid;
	event->tid = state.tid;
	event->a = rq->__sector;
	event->b = nr_bytes;
	event->c = BPF_CORE_READ(rq, q, disk, part0, bd_dev);
	if (op != REQ_OP_READ)
		event->flags |= STT_F_WRITE;
	if (error)
		event->flags |= STT_F_ERROR;
	STT_SUBMIT(event);
	return 0;
}

char LICENSE[] SEC("license") = "GPL";
