/* Records shared by the smoke BPF program and its loader. */
#ifndef SMOKE_H
#define SMOKE_H

#define SMOKE_MAX_PROBES 8

/* Presents and pipeline creations are de-duplicated independently. */
enum { SMOKE_PRESENT = 0, SMOKE_PIPELINE = 1 };

/* One outermost call. */
struct call_event {
    unsigned int pid;
    unsigned int tid;
    unsigned long long ts_ns; /* CLOCK_MONOTONIC at function entry */
    unsigned long long dur_ns;
    unsigned int slot;
    unsigned int pad;
};

#endif
