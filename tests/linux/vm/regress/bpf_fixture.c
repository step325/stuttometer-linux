#include "bpf_fixture.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <bpf/bpf.h>
#include <bpf/libbpf.h>

#define MAX_CPUS 1024

struct seen_events seen;
static struct bpf_object *object;
static struct ring_buffer *ring;
static int failures;

void die(const char *what)
{
    fprintf(stderr, "regress: %s: %s\n", what, strerror(errno));
    exit(125);
}

__u64 now_ns(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (__u64)ts.tv_sec * SEC_NS + (__u64)ts.tv_nsec;
}

void check(bool passed, const char *format, ...)
{
    va_list args;

    printf("%s ", passed ? "ok  " : "FAIL");
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
    failures += !passed;
}

int fixture_result(void)
{
    return failures ? 1 : 0;
}

static int on_event(void *context, void *data, size_t size)
{
    const struct stt_event *event = data;

    (void)context;
    if (size != sizeof(*event))
        die("event of another size");
    seen.count++;
    seen.too_long += event->dur_ns > seen.limit_ns;
    seen.pid_zero += event->pid == 0;
    if (event->dur_ns > seen.longest_ns)
        seen.longest_ns = event->dur_ns;
    return 0;
}

int fixture_map(const char *name)
{
    int fd = bpf_object__find_map_fd_by_name(object, name);

    if (fd < 0)
        die(name);
    return fd;
}

void fixture_config(__u32 target, __u64 min_sched_ns, __u64 min_block_ns)
{
    const struct stt_config config = {
        .target_tgid = target,
        .self_tgid = (__u32)getpid(),
        .min_sched_ns = min_sched_ns,
        .min_iowait_ns = min_sched_ns,
        .min_block_ns = min_block_ns,
    };
    const __u32 zero = 0;

    if (bpf_map_update_elem(fixture_map("stt_cfg"), &zero, &config, BPF_ANY))
        die("stt_cfg");
}

void fixture_open(const char *object_path)
{
    struct bpf_program *program;

    setvbuf(stdout, NULL, _IONBF, 0);
    object = bpf_object__open_file(object_path, NULL);
    if (!object || bpf_object__load(object))
        die(object_path);
    fixture_config(NO_TARGET, SEC_NS, SEC_NS);
    bpf_object__for_each_program(program, object)
        if (!bpf_program__attach(program))
            die(bpf_program__name(program));
    ring = ring_buffer__new(fixture_map("stt_system"), on_event, NULL, NULL);
    if (!ring)
        die("stt_system");
}

void fixture_drain(int milliseconds)
{
    const __u64 end = now_ns() + (__u64)milliseconds * MS_NS;

    do {
        usleep(5000);
        ring_buffer__consume(ring);
    } while (now_ns() < end);
}

void fixture_reset(__u64 limit_ns)
{
    ring_buffer__consume(ring);
    seen = (struct seen_events){ .limit_ns = limit_ns };
}

long fixture_entries(const char *map)
{
    const int fd = fixture_map(map);
    __u64 current = 0, next = 0; /* no map here has a longer index */
    long entries = 0;

    for (void *from = NULL; !bpf_map_get_next_key(fd, from, &next); from = &current) {
        current = next;
        entries++;
    }
    return entries;
}

__u64 fixture_counter(enum stt_counter counter)
{
    const int cpus = libbpf_num_possible_cpus();
    const __u32 index = counter;
    __u64 values[MAX_CPUS] = { 0 }, sum = 0;

    if (cpus < 1 || cpus > MAX_CPUS || bpf_map_lookup_elem(fixture_map("stt_counters"), &index, values))
        die("stt_counters");
    for (int cpu = 0; cpu < cpus; cpu++)
        sum += values[cpu];
    return sum;
}
