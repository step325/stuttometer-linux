// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Frames seen from the kernel alone: nothing is placed in the game, and nothing is read from it.
 *
 * When NVIDIA's Vulkan or GLX driver presents, it asks its kernel module once for a fence that tells the
 * compositor when the image is ready (explicit sync). The time of that request is the time of the frame.
 *
 * The number holds the driver's own command (0x40 + 0x1d), the direction and the size of the argument. The
 * whole of it is compared, since other drivers give the command another meaning. If a later driver changes it,
 * no frame is seen, and the capture says so.
 */
#include "stt_owner.bpf.h"

STT_FRAMES_RING;

/* DRM_IOW(DRM_COMMAND_BASE + DRM_NVIDIA_SEMSURF_EXPORT_TO_SYNCOBJ_POINT, 24 bytes), nv_drm_common_ioctl.h */
#define NVIDIA_EXPORT_TO_SYNCOBJ_POINT 0x4018645dU

/* The common entry of every graphics driver, also for 32-bit programs. */
SEC("fentry/drm_ioctl")
int BPF_PROG(on_drm_ioctl, struct file *file, unsigned int command)
{
	const struct stt_config *cfg;
	struct stt_event *event;
	__u64 now;

	if (command != NVIDIA_EXPORT_TO_SYNCOBJ_POINT)
		return 0;
	cfg = stt_get_cfg();
	if (!cfg || !stt_is_target(cfg, bpf_get_current_pid_tgid() >> 32) || !stt_is_owned())
		return 0;
	event = STT_RESERVE(stt_frames, STT_CNT_FRAMES_LOST);
	if (!event)
		return 0;
	now = bpf_ktime_get_ns();
	stt_fill(event, STT_KIND_PRESENT, now, now);
	event->c = STT_API_KERNEL_PRESENT;
	STT_SUBMIT(event);
	return 0;
}

char LICENSE[] SEC("license") = "GPL";
