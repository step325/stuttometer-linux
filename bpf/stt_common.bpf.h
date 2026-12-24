/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Maps and helpers shared by every BPF object. Each object declares the same
 * maps; the loader creates them once and hands the descriptors to the others
 * (bpf_map__reuse_fd), so one subsystem can fail to load without the rest.
 *
 * These programs only observe: no probe_write_user, no override_return, no
 * send_signal, no packet or LSM hooks.
 */
#ifndef STT_COMMON_BPF_H
#define STT_COMMON_BPF_H

#include "vmlinux.h"
#include <bpf/bpf_core_read.h>
#include <bpf/bpf_helpers.h>
#include <bpf/bpf_tracing.h>

#include "stt_abi.h"

struct {
	__uint(type, BPF_MAP_TYPE_ARRAY);
	__uint(max_entries, 1);
	__type(key, __u32);
	__type(value, struct stt_config);
} stt_cfg SEC(".maps");

struct {
	__uint(type, BPF_MAP_TYPE_PERCPU_ARRAY);
	__uint(max_entries, STT_CNT_MAX);
	__type(key, __u32);
	__type(value, __u64);
} stt_counters SEC(".maps");

static __always_inline const struct stt_config *stt_get_cfg(void)
{
	__u32 zero = 0;

	return bpf_map_lookup_elem(&stt_cfg, &zero);
}

static __always_inline void stt_count(__u32 which)
{
	__u64 *value = bpf_map_lookup_elem(&stt_counters, &which);

	if (value)
		(*value)++;
}

static __always_inline bool stt_is_target(const struct stt_config *cfg, __u32 tgid)
{
	if (cfg->target_tgid)
		return tgid == cfg->target_tgid;
	return tgid != 0 && tgid != cfg->self_tgid;
}

static __always_inline void stt_fill(struct stt_event *event, __u16 kind, __u64 now, __u64 start)
{
	__u64 id = bpf_get_current_pid_tgid();

	__builtin_memset(event, 0, sizeof(*event));
	event->ts_ns = now;
	event->dur_ns = now > start ? now - start : 0;
	event->pid = id >> 32;
	event->tid = (__u32)id;
	event->cpu = bpf_get_smp_processor_id();
	event->kind = kind;
}

/* The consumer polls every few milliseconds: no wakeup per event. */
#define STT_RESERVE(ring, lost_counter)                                              \
	({                                                                           \
		struct stt_event *__e = bpf_ringbuf_reserve(&ring, sizeof(*__e), 0); \
		if (!__e)                                                            \
			stt_count(lost_counter);                                     \
		__e;                                                                 \
	})
#define STT_SUBMIT(event) bpf_ringbuf_submit(event, BPF_RB_NO_WAKEUP)

#define STT_FRAMES_RING                              \
	struct {                                     \
		__uint(type, BPF_MAP_TYPE_RINGBUF);  \
		__uint(max_entries, 1 << 20);        \
	} stt_frames SEC(".maps")
#define STT_PROCESS_RING                             \
	struct {                                     \
		__uint(type, BPF_MAP_TYPE_RINGBUF);  \
		__uint(max_entries, 1 << 16);        \
	} stt_process SEC(".maps")
#define STT_SYSTEM_RING                              \
	struct {                                     \
		__uint(type, BPF_MAP_TYPE_RINGBUF);  \
		__uint(max_entries, 1 << 23);        \
	} stt_system SEC(".maps")

#endif /* STT_COMMON_BPF_H */
