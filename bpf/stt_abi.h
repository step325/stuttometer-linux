/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Kernel <-> user ABI of the Linux capture backend.
 *
 * Included by the BPF programs (after vmlinux.h) and by the C++ consumer
 * (after <linux/types.h>). Plain C, fixed-width types, no padding holes.
 */
#ifndef STT_ABI_H
#define STT_ABI_H

#define STT_NAME_LEN 16

enum stt_kind {
	STT_KIND_NONE = 0,
	/* frames ring */
	STT_KIND_PRESENT = 1,     /* a = swapchain or surface, b = result, c = stt_api */
	STT_KIND_PIPELINE = 2,    /* a = createInfoCount, c = stt_api */
	STT_KIND_PROC_ADDR = 3,   /* a = user address returned by the loader, c = stt_api */
	STT_KIND_AUDIO_XRUN = 7,  /* pid = owner of the PCM stream */
	/* process ring */
	STT_KIND_PROC_EXEC = 4,   /* name = comm */
	STT_KIND_PROC_RENAME = 5, /* name = new comm */
	STT_KIND_PROC_EXIT = 6,
	/* system ring */
	STT_KIND_SOFTIRQ = 16,    /* c = vector */
	STT_KIND_HARDIRQ = 17,    /* c = irq number, name = action name */
	STT_KIND_SCHED_IN = 18,   /* a = off-cpu ns, b = runqueue ns, c = prev tid, d = prev pid */
	STT_KIND_BLOCK_IO = 19,   /* a = sector, b = bytes, c = dev_t */
	STT_KIND_MAJOR_FAULT = 20,/* a = inode number, b = bytes, c = dev_t */
	STT_KIND_ANON_GROWTH = 21,/* a = fault address, b = bytes, dur = time spent in faults */
	STT_KIND_RECLAIM = 22,    /* b = bytes reclaimed */
	STT_KIND_COMPACT = 23,    /* b = bytes requested, c = order */
};

enum stt_api {
	STT_API_NONE = 0,
	STT_API_VK_PRESENT = 1,
	STT_API_EGL_SWAP = 2,
	STT_API_GLX_SWAP = 3,
	STT_API_VK_GRAPHICS_PIPELINE = 4,
	STT_API_VK_COMPUTE_PIPELINE = 5,
	STT_API_VK_GET_PROC_ADDR = 6,
	STT_API_KERNEL_PRESENT = 7, /* seen at the graphics driver's kernel side: no swapchain, no result */
};

/* Uprobe attach cookie: stt_api in the low byte plus these bits. */
#define STT_COOKIE_API_MASK 0xffULL
#define STT_COOKIE_32BIT    0x100ULL

/* stt_event.flags */
#define STT_F_WRITE         0x0001 /* BLOCK_IO: write or discard */
#define STT_F_VOLUNTARY     0x0002 /* SCHED_IN: the thread had gone to sleep by itself */
#define STT_F_PREV_BLOCKED  0x0004 /* SCHED_IN: the outgoing thread went to sleep by itself */
#define STT_F_ERROR         0x0008 /* BLOCK_IO: completed with an error */
#define STT_F_IOWAIT        0x0010 /* SCHED_IN: the thread had slept waiting for storage */

struct stt_event {
	__u64 ts_ns;  /* CLOCK_MONOTONIC at completion */
	__u64 dur_ns;
	__u64 a;
	__u64 b;
	__u32 pid;    /* thread group id, init pid namespace */
	__u32 tid;
	__u32 c;
	__u32 d;
	__u32 cpu;
	__u16 kind;
	__u16 flags;
	char name[STT_NAME_LEN];
};

#define STT_NO_PROCESS 0xffffffffU

/* Single-entry array map, written by user space only. */
struct stt_config {
	__u32 target_tgid; /* 0 = every process, STT_NO_PROCESS = none yet */
	__u32 self_tgid;   /* never reported */
	__u64 min_softirq_ns;
	__u64 min_hardirq_ns;
	__u64 min_sched_ns;
	__u64 min_iowait_ns; /* sleeps waiting for storage: short ones add up */
	__u64 min_block_ns; /* non-target requests only; the target's are all reported */
	__u64 min_fault_ns;
	__u64 min_stall_ns; /* reclaim, compaction */
	__u64 min_pipeline_ns;
	/* While waiting for a game: the start of its name, lower case. */
	char wanted_name[STT_NAME_LEN];
	__u32 wanted_length; /* 0 = no name to wait for, below STT_NAME_LEN */
	__u32 generation; /* changes with every new filter */
};

/* Per-CPU counters, summed by user space. */
enum stt_counter {
	STT_CNT_FRAMES_LOST = 0, /* frames ring full */
	STT_CNT_SYSTEM_LOST = 1, /* system ring full */
	STT_CNT_MAP_FULL = 2,    /* in-flight table full */
	STT_CNT_MAX = 3,
};

#endif /* STT_ABI_H */
