// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * ALSA playback underruns. The probed function lives in the snd_pcm module,
 * so this object is optional: it fails to load when the module is absent.
 *
 * Do not probe __snd_pcm_xrun: it exists as a symbol and attaches cleanly, but
 * the compiler inlines it into the hot path and the probe never fires.
 */
#include "stt_common.bpf.h"

STT_FRAMES_RING;

#pragma clang attribute push(__attribute__((preserve_access_index)), apply_to = record)
struct snd_pcm_runtime {
	int state;
};

struct snd_pcm_substream {
	struct pid *pid;
	int stream;
	struct snd_pcm_runtime *runtime;
};
#pragma clang attribute pop

#define STT_PCM_STREAM_PLAYBACK 0
#define STT_PCM_STATE_XRUN      4
#define STT_EPIPE               32

SEC("fexit/snd_pcm:snd_pcm_update_hw_ptr0")
int BPF_PROG(on_pcm_xrun, struct snd_pcm_substream *substream, unsigned int in_interrupt, int ret)
{
	__u64 now = bpf_ktime_get_ns();
	struct stt_event *event;

	/* -EPIPE alone also means "drained normally". */
	if (ret != -STT_EPIPE || substream->stream != STT_PCM_STREAM_PLAYBACK ||
	    substream->runtime->state != STT_PCM_STATE_XRUN)
		return 0;
	event = STT_RESERVE(stt_frames, STT_CNT_FRAMES_LOST);
	if (!event)
		return 0;
	stt_fill(event, STT_KIND_AUDIO_XRUN, now, now);
	event->pid = BPF_CORE_READ(substream, pid, numbers[0].nr);
	event->tid = event->pid;
	STT_SUBMIT(event);
	return 0;
}

char LICENSE[] SEC("license") = "GPL";
