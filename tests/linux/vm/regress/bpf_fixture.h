/* Loads one compiled BPF object without the rest of the program, to look inside its maps. */
#ifndef BPF_FIXTURE_H
#define BPF_FIXTURE_H

#include <stdbool.h>
#include <linux/types.h>

#include "stt_abi.h"

#define NO_TARGET 0xffffffffu /* no process has this id */
#define MS_NS 1000000ull
#define SEC_NS 1000000000ull

/* What the system ring delivered since the last fixture_reset(). */
struct seen_events {
    __u64 count;
    __u64 too_long;  /* longer than limit_ns */
    __u64 longest_ns;
    __u64 limit_ns;
    __u64 pid_zero;
};
extern struct seen_events seen;

void fixture_open(const char *object_path);
void fixture_reset(__u64 limit_ns);
/* Consumes the ring every few milliseconds, as the program does. */
void fixture_drain(int milliseconds);
void fixture_config(__u32 target, __u64 min_sched_ns, __u64 min_block_ns);
int fixture_map(const char *name);
long fixture_entries(const char *map);
__u64 fixture_counter(enum stt_counter counter);

__u64 now_ns(void);
/* Prints the verdict; fixture_result() is the exit code. */
void check(bool passed, const char *format, ...) __attribute__((format(printf, 2, 3)));
int fixture_result(void);
void die(const char *what) __attribute__((noreturn));

#endif /* BPF_FIXTURE_H */
