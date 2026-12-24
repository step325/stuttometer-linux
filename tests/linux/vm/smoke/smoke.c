/*
 * Smoke loader: smoke_probe <pid> <out.json> <probe>...   (see probes.h)
 * The target must be stopped (fake_game --wait-stop); it is resumed once attached.
 * SMOKE_NO_DEDUP=1 disables the outermost call rule (negative test).
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <bpf/libbpf.h>

#include "probes.h"
#include "smoke.h"
#include "target.h"

#define MAX_EVENTS 100000

static struct call_event events[MAX_EVENTS];
static size_t event_count;

static int on_event(void *ctx, void *data, size_t size)
{
    (void)ctx;
    if (size == sizeof(struct call_event) && event_count < MAX_EVENTS)
        events[event_count++] = *(const struct call_event *)data;
    return 0;
}

static int write_report(const char *out, const struct smoke_bpf *skel, char **specs, int count)
{
    FILE *file = fopen(out, "w");

    if (!file)
        return -1;
    fprintf(file, "{\"sched_switch\": %llu, \"dropped\": %llu, \"probes\": [",
            (unsigned long long)skel->bss->sched_switches,
            (unsigned long long)skel->bss->dropped);
    for (int i = 0; i < count; i++)
        fprintf(file, "%s\"%s\"", i ? ", " : "", specs[i]); /* fixed names, no escaping */
    fprintf(file, "], \"hits\": [");
    for (int i = 0; i < count; i++)
        fprintf(file, "%s%llu", i ? ", " : "", (unsigned long long)skel->bss->hits[i]);
    fprintf(file, "], \"events\": [");
    for (size_t i = 0; i < event_count; i++)
        fprintf(file,
                "%s\n {\"pid\": %u, \"tid\": %u, \"ts_ns\": %llu, \"dur_ns\": %llu, "
                "\"slot\": %u}",
                i ? "," : "", events[i].pid, events[i].tid, events[i].ts_ns, events[i].dur_ns,
                events[i].slot);
    fprintf(file, "]}\n");
    return fclose(file);
}

/* Resumes the target and collects events until it exits. */
static int collect(struct smoke_bpf *skel, int pid)
{
    struct ring_buffer *ring =
        ring_buffer__new(bpf_map__fd(skel->maps.events), on_event, NULL, NULL);
    char state;

    if (!ring || kill(pid, SIGCONT)) {
        ring_buffer__free(ring);
        return -1;
    }
    do {
        ring_buffer__poll(ring, 50);
        state = target_state(pid);
    } while (state && state != 'Z');
    ring_buffer__consume(ring);
    ring_buffer__free(ring);
    return 0;
}

static int trace(struct smoke_bpf *skel, int pid, char **specs, int count)
{
    skel->links.on_sched_switch = bpf_program__attach(skel->progs.on_sched_switch);
    if (!skel->links.on_sched_switch)
        return -1;
    for (int i = 0; i < count; i++)
        if (attach_probe(skel, pid, specs[i], i))
            return -1;
    return collect(skel, pid);
}

int main(int argc, char **argv)
{
    int pid = argc > 3 ? atoi(argv[1]) : 0;
    int count = argc - 3, rc = 1;
    const char *no_dedup = getenv("SMOKE_NO_DEDUP");
    struct smoke_bpf *skel;

    if (pid <= 0 || count > SMOKE_MAX_PROBES) {
        fprintf(stderr, "usage: smoke_probe <pid> <out.json> <probe>...\n");
        return 2;
    }
    if (wait_until_stopped(pid)) {
        fprintf(stderr, "smoke_probe: target not stopped\n");
        return 1;
    }
    skel = smoke_bpf__open();
    if (!skel)
        return 1;
    skel->rodata->target_tgid = (unsigned int)pid;
    skel->rodata->no_dedup = no_dedup && !strcmp(no_dedup, "1");
    if (smoke_bpf__load(skel) || trace(skel, pid, argv + 3, count)
        || write_report(argv[2], skel, argv + 3, count))
        fprintf(stderr, "smoke_probe: failed\n");
    else
        rc = 0;
    smoke_bpf__destroy(skel);
    return rc;
}
