// SPDX-License-Identifier: GPL-2.0
/*
 * Smoke probe: counts sched_switch and times the outermost call of each thread among
 * several probed functions (loader trampoline and driver).
 *
 * Outermost is decided by the stack pointer. An entry below the one being timed is
 * nested (real call); an entry at the same one is a tail jump and replaces it. The call
 * is reported by the return that unwinds above the timed entry.
 */
#include "vmlinux.h"
#include <bpf/bpf_helpers.h>
#include <bpf/bpf_tracing.h>

#include "smoke.h"

const volatile __u32 target_tgid;
const volatile bool no_dedup; /* negative test: every probe is timed on its own */

__u64 sched_switches;
__u64 dropped;
__u64 hits[SMOKE_MAX_PROBES];

struct call_key {
    __u32 tid;
    __u32 group;
};

struct call_state {
    __u64 ts_ns;
    __u64 sp;
};

struct {
    __uint(type, BPF_MAP_TYPE_HASH);
    __uint(max_entries, 1024);
    __type(key, struct call_key);
    __type(value, struct call_state);
} calls SEC(".maps");

struct {
    __uint(type, BPF_MAP_TYPE_RINGBUF);
    __uint(max_entries, 1 << 20);
} events SEC(".maps");

SEC("tracepoint/sched/sched_switch")
int on_sched_switch(void *ctx)
{
    __sync_fetch_and_add(&sched_switches, 1);
    return 0;
}

/* The attach cookie is probe index << 8 | slot. */
static __always_inline struct call_key make_key(__u64 cookie)
{
    struct call_key key = {
        .tid = (__u32)bpf_get_current_pid_tgid(),
        .group = no_dedup ? cookie : cookie & 0xff,
    };

    return key;
}

SEC("uprobe")
int on_entry(struct pt_regs *ctx)
{
    __u64 cookie = bpf_get_attach_cookie(ctx);
    struct call_key key = make_key(cookie);
    struct call_state fresh = { .sp = PT_REGS_SP(ctx) };
    struct call_state *state;

    if (bpf_get_current_pid_tgid() >> 32 != target_tgid)
        return 0;
    __sync_fetch_and_add(&hits[(cookie >> 8) & (SMOKE_MAX_PROBES - 1)], 1);
    state = bpf_map_lookup_elem(&calls, &key);
    if (state && fresh.sp < state->sp)
        return 0;
    fresh.ts_ns = bpf_ktime_get_ns();
    bpf_map_update_elem(&calls, &key, &fresh, BPF_ANY);
    return 0;
}

SEC("uretprobe")
int on_return(struct pt_regs *ctx)
{
    __u64 cookie = bpf_get_attach_cookie(ctx);
    __u64 id = bpf_get_current_pid_tgid();
    __u64 now = bpf_ktime_get_ns();
    struct call_key key = make_key(cookie);
    struct call_event *event;
    struct call_state *state;

    if (id >> 32 != target_tgid)
        return 0;
    state = bpf_map_lookup_elem(&calls, &key);
    if (!state || PT_REGS_SP(ctx) <= state->sp)
        return 0;
    event = bpf_ringbuf_reserve(&events, sizeof(*event), 0);
    if (event) {
        event->pid = id >> 32;
        event->tid = (__u32)id;
        event->ts_ns = state->ts_ns;
        event->dur_ns = now - state->ts_ns;
        event->slot = cookie & 0xff;
        event->pad = 0;
        bpf_ringbuf_submit(event, 0);
    } else {
        __sync_fetch_and_add(&dropped, 1);
    }
    bpf_map_delete_elem(&calls, &key);
    return 0;
}

char LICENSE[] SEC("license") = "GPL";
