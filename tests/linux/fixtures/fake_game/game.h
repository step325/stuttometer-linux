/* Internal interface of the fake game. All timestamps are CLOCK_MONOTONIC ns. */
#ifndef FAKE_GAME_H
#define FAKE_GAME_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define MAX_STALLS 64

enum stall_kind { STALL_SLEEP, STALL_CPU, STALL_DISK, STALL_PAGEFAULT, STALL_ALLOC, STALL_PIPELINE, STALL_KINDS };

struct stall {
    enum stall_kind kind;
    long at_ms;
    long value; /* ms for sleep and cpu, MB otherwise */
    int threads, cpu, rt, major;
    int compute, worker, use_export;          /* stall-pipeline */
    int compile_tid, compile_failed;
    uint64_t compile_cpu_ns;
    int fd; /* backing file of a major page fault stall */
    /* measured */
    int done, direct_io, rt_used;
    size_t frame;
    uint64_t start_ns, end_ns, cpu_ns;
    long minflt, majflt;
};

struct frame {
    uint64_t before_ns, after_ns;
    int via; /* VIA_EXPORT or VIA_PROCADDR */
};

struct options {
    const char *api, *out, *disk_dir;
    const char *mangohud_dir; /* NULL: no log */
    char *late_library;       /* loaded late_ms after the first frame */
    long late_ms;
    double fps, duration_s;
    unsigned present_us;
    int thread, wait_stop, via;
    struct stall stalls[MAX_STALLS];
    size_t stall_count;
};

struct result {
    int present_tid;
    uint64_t start_ns;
    struct frame *frames;
    size_t frame_count, frame_capacity;
};

extern const char *const stall_names[STALL_KINDS];

uint64_t now_ns(clockid_t clock);
int parse_options(struct options *opts, int argc, char **argv);
int stall_prepare(struct stall *stall, const char *disk_dir);
int stall_run(struct stall *stall, const char *disk_dir);
int stall_cpu(struct stall *stall);
int stall_pipeline(struct stall *stall);
int stall_alloc(long megabytes);
int stall_pagefault(const struct stall *stall);
int prepare_fault_file(const char *dir, long megabytes);
int scratch_file(const char *dir);
int write_megabytes(int fd, long megabytes, void *chunk);
int mangohud_log_present(const char *dir);
int write_truth(const struct options *opts, const struct result *result);

#endif
