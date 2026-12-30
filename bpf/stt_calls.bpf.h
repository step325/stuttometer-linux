/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Timing of user-space calls with an entry and a return uprobe.
 *
 * The same present crosses several probed functions on one thread (loader
 * trampoline, layers, driver). Only the outermost call is reported: a nested
 * call runs on a lower stack address than the call that is being timed.
 */
#ifndef STT_CALLS_BPF_H
#define STT_CALLS_BPF_H

#include "stt_common.bpf.h"

/* No call that is still running is older: the entry belongs to a killed thread whose id was used again. */
#define CALL_LIMIT_NS (60ULL * 1000 * 1000 * 1000)

struct call_state {
	__u64 start_ns;
	__u64 sp;
	__u64 object;
	__u64 api;
};

struct call_key {
	__u32 tid;
	__u32 slot; /* presents and pipelines may nest into each other */
};

struct {
	__uint(type, BPF_MAP_TYPE_LRU_HASH);
	__uint(max_entries, 8192);
	__type(key, struct call_key);
	__type(value, struct call_state);
} calls SEC(".maps");

enum { SLOT_PRESENT = 0, SLOT_PIPELINE = 1, SLOT_PROC_ADDR = 2 };

static __always_inline __u64 read_arg(struct pt_regs *ctx, int index, bool is32)
{
	__u32 value = 0;

	if (is32) {
		bpf_probe_read_user(&value, sizeof(value),
				    (void *)(PT_REGS_SP(ctx) + 4 + 4 * index));
		return value;
	}
	switch (index) {
	case 0: return PT_REGS_PARM1(ctx);
	case 1: return PT_REGS_PARM2(ctx);
	case 2: return PT_REGS_PARM3(ctx);
	default: return 0;
	}
}

static __always_inline int enter_call(struct pt_regs *ctx, __u32 slot, __u64 api, __u64 object)
{
	struct call_key key = { .tid = (__u32)bpf_get_current_pid_tgid(), .slot = slot };
	struct call_state fresh = { .sp = PT_REGS_SP(ctx), .object = object, .api = api };
	struct call_state *state = bpf_map_lookup_elem(&calls, &key);

	/* A stale entry (missed return) sits at or below the new call's stack pointer. */
	fresh.start_ns = bpf_ktime_get_ns();
	if (state && fresh.sp < state->sp && fresh.start_ns - state->start_ns < CALL_LIMIT_NS)
		return 0;
	if (bpf_map_update_elem(&calls, &key, &fresh, BPF_ANY))
		stt_count(STT_CNT_MAP_FULL);
	return 0;
}

/* Copies out the state when the outermost call returns. */
static __always_inline bool leave_call(struct pt_regs *ctx, __u32 slot, struct call_state *out)
{
	struct call_key key = { .tid = (__u32)bpf_get_current_pid_tgid(), .slot = slot };
	struct call_state *state = bpf_map_lookup_elem(&calls, &key);

	if (!state || PT_REGS_SP(ctx) <= state->sp)
		return false;
	*out = *state;
	bpf_map_delete_elem(&calls, &key);
	return true;
}

#endif /* STT_CALLS_BPF_H */
