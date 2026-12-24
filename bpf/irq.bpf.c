// SPDX-License-Identifier: GPL-2.0-or-later
/* Long softirq and hardirq handlers: the Linux counterparts of DPC and ISR. */
#include "stt_common.bpf.h"

STT_SYSTEM_RING;

struct {
	__uint(type, BPF_MAP_TYPE_PERCPU_ARRAY);
	__uint(max_entries, 2);
	__type(key, __u32);
	__type(value, __u64);
} irq_start SEC(".maps");

enum { START_SOFTIRQ = 0, START_HARDIRQ = 1 };

static __always_inline int begin(__u32 slot)
{
	__u64 *start = bpf_map_lookup_elem(&irq_start, &slot);

	if (start)
		*start = bpf_ktime_get_ns();
	return 0;
}

/* Returns the start time and clears it, or 0 when the handler was short. */
static __always_inline __u64 finish(__u32 slot, __u64 now, __u64 min_ns)
{
	__u64 *start = bpf_map_lookup_elem(&irq_start, &slot);
	__u64 begun;

	if (!start || !*start)
		return 0;
	begun = *start;
	*start = 0;
	return now - begun >= min_ns ? begun : 0;
}

SEC("tp_btf/softirq_entry")
int BPF_PROG(on_softirq_entry, unsigned int vector)
{
	return begin(START_SOFTIRQ);
}

SEC("tp_btf/softirq_exit")
int BPF_PROG(on_softirq_exit, unsigned int vector)
{
	const struct stt_config *cfg = stt_get_cfg();
	__u64 now = bpf_ktime_get_ns(), begun;
	struct stt_event *event;

	begun = cfg ? finish(START_SOFTIRQ, now, cfg->min_softirq_ns) : 0;
	if (!begun)
		return 0;
	event = STT_RESERVE(stt_system, STT_CNT_SYSTEM_LOST);
	if (!event)
		return 0;
	stt_fill(event, STT_KIND_SOFTIRQ, now, begun);
	event->c = vector;
	STT_SUBMIT(event);
	return 0;
}

SEC("tp_btf/irq_handler_entry")
int BPF_PROG(on_hardirq_entry, int irq, struct irqaction *action)
{
	return begin(START_HARDIRQ);
}

SEC("tp_btf/irq_handler_exit")
int BPF_PROG(on_hardirq_exit, int irq, struct irqaction *action, int ret)
{
	const struct stt_config *cfg = stt_get_cfg();
	__u64 now = bpf_ktime_get_ns(), begun;
	struct stt_event *event;

	begun = cfg ? finish(START_HARDIRQ, now, cfg->min_hardirq_ns) : 0;
	if (!begun)
		return 0;
	event = STT_RESERVE(stt_system, STT_CNT_SYSTEM_LOST);
	if (!event)
		return 0;
	stt_fill(event, STT_KIND_HARDIRQ, now, begun);
	event->c = irq;
	bpf_probe_read_kernel_str(event->name, sizeof(event->name), action->name);
	STT_SUBMIT(event);
	return 0;
}

char LICENSE[] SEC("license") = "GPL";
