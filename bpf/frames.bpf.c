// SPDX-License-Identifier: GPL-2.0-or-later
/* Frame delivery and pipeline compilation, observed with uprobes. */
#include "stt_calls.bpf.h"
#include "stt_owner.bpf.h"

STT_FRAMES_RING;

/* A thread of the target, and of the user who started the capture. */
static __always_inline bool is_observed(const struct stt_config *cfg)
{
	return cfg && stt_is_target(cfg, bpf_get_current_pid_tgid() >> 32) && stt_is_owned();
}

/* First swapchain handle of VkPresentInfoKHR (handles are 64-bit on both ABIs). */
static __always_inline __u64 read_swapchain(__u64 info, bool is32)
{
	__u64 array = 0, handle = 0;
	__u32 array32 = 0;

	if (is32) {
		bpf_probe_read_user(&array32, sizeof(array32), (void *)(info + 20));
		array = array32;
	} else {
		bpf_probe_read_user(&array, sizeof(array), (void *)(info + 40));
	}
	if (array)
		bpf_probe_read_user(&handle, sizeof(handle), (void *)array);
	return handle;
}

SEC("uprobe.multi")
int present_enter(struct pt_regs *ctx)
{
	__u64 cookie = bpf_get_attach_cookie(ctx);
	__u64 api = cookie & STT_COOKIE_API_MASK;
	bool is32 = cookie & STT_COOKIE_32BIT;
	const struct stt_config *cfg = stt_get_cfg();
	__u64 object;

	if (!is_observed(cfg))
		return 0;
	object = read_arg(ctx, 1, is32); /* EGLSurface, GLXDrawable or VkPresentInfoKHR * */
	if (api == STT_API_VK_PRESENT)
		object = read_swapchain(object, is32);
	return enter_call(ctx, SLOT_PRESENT, api, object);
}

SEC("uretprobe.multi")
int present_leave(struct pt_regs *ctx)
{
	struct stt_event *event;
	struct call_state call;

	if (!leave_call(ctx, SLOT_PRESENT, &call))
		return 0;
	event = STT_RESERVE(stt_frames, STT_CNT_FRAMES_LOST);
	if (!event)
		return 0;
	stt_fill(event, STT_KIND_PRESENT, bpf_ktime_get_ns(), call.start_ns);
	event->a = call.object;
	event->b = (__u64)(__s64)(__s32)PT_REGS_RC(ctx);
	event->c = call.api;
	STT_SUBMIT(event);
	return 0;
}

SEC("uprobe.multi")
int pipeline_enter(struct pt_regs *ctx)
{
	__u64 cookie = bpf_get_attach_cookie(ctx);
	const struct stt_config *cfg = stt_get_cfg();
	bool is32 = cookie & STT_COOKIE_32BIT;
	__u64 count;

	if (!is_observed(cfg))
		return 0;
	/* (device, 64-bit pipelineCache, count, ...): the cache takes two 32-bit slots. */
	count = (__u32)read_arg(ctx, is32 ? 3 : 2, is32);
	return enter_call(ctx, SLOT_PIPELINE, cookie & STT_COOKIE_API_MASK, count);
}

SEC("uretprobe.multi")
int pipeline_leave(struct pt_regs *ctx)
{
	const struct stt_config *cfg = stt_get_cfg();
	__u64 now = bpf_ktime_get_ns();
	struct stt_event *event;
	struct call_state call;

	if (!cfg || !leave_call(ctx, SLOT_PIPELINE, &call))
		return 0;
	if (now - call.start_ns < cfg->min_pipeline_ns)
		return 0;
	event = STT_RESERVE(stt_frames, STT_CNT_FRAMES_LOST);
	if (!event)
		return 0;
	stt_fill(event, STT_KIND_PIPELINE, now, call.start_ns);
	event->a = call.object;
	event->c = call.api;
	STT_SUBMIT(event);
	return 0;
}

static __always_inline __u64 classify_name(const char *name)
{
	if (!bpf_strncmp(name, 32, "vkQueuePresentKHR"))
		return STT_API_VK_PRESENT;
	if (!bpf_strncmp(name, 32, "vkCreateGraphicsPipelines"))
		return STT_API_VK_GRAPHICS_PIPELINE;
	if (!bpf_strncmp(name, 32, "vkCreateComputePipelines"))
		return STT_API_VK_COMPUTE_PIPELINE;
	return STT_API_NONE;
}

/* vkGetDeviceProcAddr(device, name): tells user space where the game's pointers lead. */
SEC("uprobe.multi")
int proc_addr_enter(struct pt_regs *ctx)
{
	bool is32 = bpf_get_attach_cookie(ctx) & STT_COOKIE_32BIT;
	const struct stt_config *cfg = stt_get_cfg();
	char name[32] = {};
	__u64 api;

	if (!is_observed(cfg))
		return 0;
	if (bpf_probe_read_user_str(name, sizeof(name), (void *)read_arg(ctx, 1, is32)) < 0)
		return 0;
	api = classify_name(name);
	return api ? enter_call(ctx, SLOT_PROC_ADDR, api, 0) : 0;
}

SEC("uretprobe.multi")
int proc_addr_leave(struct pt_regs *ctx)
{
	struct stt_event *event;
	struct call_state call;

	if (!leave_call(ctx, SLOT_PROC_ADDR, &call) || !PT_REGS_RC(ctx))
		return 0;
	event = STT_RESERVE(stt_frames, STT_CNT_FRAMES_LOST);
	if (!event)
		return 0;
	stt_fill(event, STT_KIND_PROC_ADDR, bpf_ktime_get_ns(), call.start_ns);
	event->a = PT_REGS_RC(ctx);
	event->c = call.api;
	STT_SUBMIT(event);
	return 0;
}

char LICENSE[] SEC("license") = "GPL";
