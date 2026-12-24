/*
 * A thread that has ended must leave nothing in off_threads (sched.bpf.c). Its last context
 * switch comes after sched_process_exit and used to put it back: the table filled up, and the
 * next thread with the same id seemed to have waited since then.
 *
 * Nearest existing test: vm_causes. It sees reports, not tables, and its game keeps its threads.
 */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

#include "bpf_fixture.h"

#define TABLE "off_threads"
#define TABLE_SIZE 65536

static void *do_nothing(void *arg)
{
    return arg;
}

struct spawner {
    pid_t pid;
    int done;
};

/* A process that starts and ends threads one by one, says so, and then sleeps. */
static struct spawner run_spawner(int threads)
{
    int go[2], done[2];
    struct spawner child = { 0 };
    char byte = 0;

    if (pipe(go) || pipe(done))
        die("pipe");
    child.pid = fork();
    if (child.pid == 0) {
        if (read(go[0], &byte, 1) != 1)
            _exit(1);
        for (int i = 0; i < threads; i++) {
            pthread_t thread;

            if (pthread_create(&thread, NULL, do_nothing, NULL) || pthread_join(thread, NULL))
                _exit(1);
        }
        if (write(done[1], &byte, 1) != 1)
            _exit(1);
        for (;;)
            pause();
    }
    fixture_config((__u32)child.pid, MS_NS, SEC_NS);
    if (write(go[1], &byte, 1) != 1)
        die("start of the threads");
    close(go[0]);
    close(go[1]);
    close(done[1]);
    child.done = done[0];
    return child;
}

static void wait_spawner(const struct spawner *child)
{
    char byte;

    if (read(child->done, &byte, 1) != 1)
        die("the threads did not run");
    close(child->done);
    fixture_drain(200);
}

static void end(pid_t pid)
{
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
}

static void limit_ids(int highest)
{
    FILE *file = fopen("/proc/sys/kernel/pid_max", "w");

    if (!file || fprintf(file, "%d", highest) < 0 || fclose(file))
        die("pid_max");
}

static void test_table_does_not_fill(void)
{
    struct spawner child;
    pid_t sleeper;

    limit_ids(4 * TABLE_SIZE);
    child = run_spawner(TABLE_SIZE + 5000);
    wait_spawner(&child);
    check(fixture_entries(TABLE) <= 1, "one live thread, %ld entries", fixture_entries(TABLE));
    end(child.pid);
    check(fixture_entries(TABLE) == 0, "target gone, %ld entries", fixture_entries(TABLE));
    check(fixture_counter(STT_CNT_MAP_FULL) == 0, "table full %llu times", fixture_counter(STT_CNT_MAP_FULL));

    sleeper = fork();
    if (sleeper == 0)
        for (;;)
            usleep(5000);
    fixture_config((__u32)sleeper, MS_NS, SEC_NS);
    fixture_drain(100);
    fixture_reset(~0ull);
    fixture_drain(1000);
    check(seen.count >= 50, "a new target that sleeps 5 ms at a time gives %llu events in 1 s", seen.count);
    end(sleeper);
}

/* The second process gets the thread ids of the first and lives less than the pause between them. */
static void test_reused_ids(void)
{
    const __u64 pause_ns = 3 * SEC_NS;
    struct spawner child;
    __u64 start;

    limit_ids(2000);
    child = run_spawner(3000);
    wait_spawner(&child);
    end(child.pid);
    sleep(pause_ns / SEC_NS);
    fixture_reset(pause_ns);
    start = now_ns();
    child = run_spawner(3000);
    wait_spawner(&child);
    check(now_ns() - start < pause_ns, "second process observed for %llu ms", (now_ns() - start) / MS_NS);
    check(seen.too_long == 0, "%llu waits longer than its life, longest %llu ms", seen.too_long,
          seen.longest_ns / MS_NS);
    end(child.pid);
}

int main(void)
{
    fixture_open("sched.bpf.o");
    test_table_does_not_fill();
    test_reused_ids();
    return fixture_result();
}
