/*
 * Requests seen by block.bpf.c. When the disk scheduler merges two requests, the absorbed one
 * never completes: its entry used to stay, and gave its old start time to the next request at
 * the same address. Also: lost requests are counted, and the time threshold spares no process.
 *
 * Nearest existing test: vm_causes. Its disk has no scheduler and it sees reports, not tables.
 *
 * usage: disk DISK_NAME SCHEDULER...
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <bpf/bpf.h>

#include "bpf_fixture.h"
#include "direct_io.h"

#define TABLE "requests"
#define ROUNDS 40

struct request_state { /* as in block.bpf.c */
    __u64 start_ns;
    __u32 pid;
    __u32 tid;
};

static char device[64];

static void set_scheduler(const char *disk, const char *name)
{
    char path[128];
    FILE *file;

    snprintf(path, sizeof(path), "/sys/block/%s/queue/scheduler", disk);
    file = fopen(path, "w");
    if (!file || fputs(name, file) < 0 || fclose(file))
        die(name);
}

static unsigned long merged_writes(const char *disk)
{
    char path[128];
    unsigned long merged = 0;
    FILE *file;

    snprintf(path, sizeof(path), "/sys/block/%s/stat", disk);
    file = fopen(path, "r");
    if (!file || fscanf(file, "%*u %*u %*u %*u %*u %lu", &merged) != 1)
        die(path);
    fclose(file);
    return merged;
}

static void test_merged_requests(const char *disk, const char *scheduler)
{
    const __u64 pause_ns = 3 * SEC_NS;
    unsigned long merged = merged_writes(disk);
    __u64 start;

    set_scheduler(disk, scheduler);
    fixture_config(NO_TARGET, SEC_NS, MS_NS);
    write_shuffled(device, ROUNDS);
    fixture_drain(500);
    merged = merged_writes(disk) - merged;
    check(!strcmp(scheduler, "none") || merged > 0, "%s: %lu merges", scheduler, merged);
    check(fixture_entries(TABLE) == 0, "%s: idle disk, %ld entries", scheduler, fixture_entries(TABLE));

    sleep(pause_ns / SEC_NS);
    fixture_reset(pause_ns);
    start = now_ns();
    write_shuffled(device, ROUNDS);
    fixture_drain(200);
    check(now_ns() - start < pause_ns, "%s: second round took %llu ms", scheduler, (now_ns() - start) / MS_NS);
    check(seen.count > 0 && seen.too_long == 0, "%s: %llu requests longer than that, longest %llu ms", scheduler,
          seen.too_long, seen.longest_ns / MS_NS);
}

/* Fills the table with addresses that no request has. */
static void test_lost_requests_are_counted(void)
{
    const struct request_state filler = { 0 };
    const int fd = fixture_map(TABLE);
    __u64 address = 1;

    check(fixture_counter(STT_CNT_MAP_FULL) == 0, "nothing lost so far: %llu", fixture_counter(STT_CNT_MAP_FULL));
    while (!bpf_map_update_elem(fd, &address, &filler, BPF_NOEXIST))
        address++;
    if (errno != E2BIG)
        die("filling the table");
    write_shuffled(device, 1);
    check(fixture_counter(STT_CNT_MAP_FULL) > 0, "table full: %llu requests counted as lost",
          fixture_counter(STT_CNT_MAP_FULL));
    while (--address)
        bpf_map_delete_elem(fd, &address);
}

/*
 * Requests started from the idle task have pid 0, which is also "no target" in the filter.
 * The start time written here lies in the past: the program reads the clock before the entry, so an entry
 * rewritten in between with the current time would start after its own end, which no real request does.
 */
static void test_idle_task_is_filtered(void)
{
    const int fd = fixture_map(TABLE);
    const __u64 end = now_ns() + 2 * SEC_NS, age_ns = 10 * SEC_NS;
    unsigned long rewritten = 0;
    pid_t writer;

    fixture_config(0, SEC_NS, 60 * SEC_NS);
    fixture_drain(100);
    fixture_reset(~0ull);
    writer = fork();
    if (writer == 0) {
        write_shuffled(device, 100);
        _exit(0);
    }
    while (now_ns() < end) {
        struct request_state idle = { .start_ns = now_ns() - age_ns };
        __u64 address;

        if (!bpf_map_get_next_key(fd, NULL, &address) && !bpf_map_update_elem(fd, &address, &idle, BPF_EXIST))
            rewritten++;
    }
    fixture_drain(200);
    check(rewritten > 100, "%lu requests given to the idle task", rewritten);
    check(seen.count == 0, "%llu requests under the threshold reported, %llu of the idle task, longest %llu ms",
          seen.count, seen.pid_zero, seen.longest_ns / MS_NS);
}

int main(int argc, char **argv)
{
    if (argc < 3)
        return 2;
    snprintf(device, sizeof(device), "/dev/%s", argv[1]);
    fixture_open("block.bpf.o");
    for (int i = 2; i < argc; i++)
        test_merged_requests(argv[1], argv[i]);
    test_lost_requests_are_counted();
    test_idle_task_is_filtered();
    return fixture_result();
}
