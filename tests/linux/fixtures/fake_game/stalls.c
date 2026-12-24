/* Dispatches a stall and measures it; disk stall. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#include "game.h"

#define CHUNK (1024 * 1024)

/* An anonymous (already unlinked) file in dir. */
int scratch_file(const char *dir)
{
    char path[4096];
    int fd;

    if (snprintf(path, sizeof(path), "%s/fake_game.XXXXXX", dir) >= (int)sizeof(path))
        return -1;
    fd = mkstemp(path);
    if (fd >= 0)
        unlink(path);
    return fd;
}

int write_megabytes(int fd, long megabytes, void *chunk)
{
    memset(chunk, 0x5a, CHUNK);
    for (long i = 0; i < megabytes; i++)
        if (write(fd, chunk, CHUNK) != CHUNK)
            return -1;
    return fdatasync(fd);
}

/* Synchronous write and read back, bypassing the page cache where possible. */
static int stall_disk(struct stall *stall, const char *dir)
{
    void *chunk = NULL;
    int fd = scratch_file(dir);
    int rc = -1;

    if (fd < 0)
        return -1;
    stall->direct_io = fcntl(fd, F_SETFL, O_DIRECT) == 0;
    if (!posix_memalign(&chunk, 4096, CHUNK) && !write_megabytes(fd, stall->value, chunk)) {
        posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
        rc = lseek(fd, 0, SEEK_SET) == 0 ? 0 : -1;
        for (long i = 0; !rc && i < stall->value; i++)
            rc = read(fd, chunk, CHUNK) == CHUNK ? 0 : -1;
    }
    free(chunk);
    close(fd);
    return rc;
}

/* Work that must not be counted in the stall itself. */
int stall_prepare(struct stall *stall, const char *disk_dir)
{
    if (stall->kind != STALL_PAGEFAULT || !stall->major)
        return 0;
    stall->fd = prepare_fault_file(disk_dir, stall->value);
    return stall->fd < 0 ? -1 : 0;
}

static int stall_execute(struct stall *stall, const char *disk_dir)
{
    struct timespec nap = { stall->value / 1000, (stall->value % 1000) * 1000000L };

    switch (stall->kind) {
    case STALL_SLEEP:
        return nanosleep(&nap, NULL);
    case STALL_CPU:
        return stall_cpu(stall);
    case STALL_DISK:
        return stall_disk(stall, disk_dir);
    case STALL_PAGEFAULT:
        return stall_pagefault(stall);
    case STALL_ALLOC:
        return stall_alloc(stall->value);
    case STALL_PIPELINE:
        return stall_pipeline(stall);
    default:
        return -1;
    }
}

int stall_run(struct stall *stall, const char *disk_dir)
{
    struct rusage before, after;
    uint64_t cpu_start;
    int rc;

    getrusage(RUSAGE_THREAD, &before);
    cpu_start = now_ns(CLOCK_THREAD_CPUTIME_ID);
    stall->start_ns = now_ns(CLOCK_MONOTONIC);
    rc = stall_execute(stall, disk_dir);
    stall->end_ns = now_ns(CLOCK_MONOTONIC);
    stall->cpu_ns = now_ns(CLOCK_THREAD_CPUTIME_ID) - cpu_start;
    getrusage(RUSAGE_THREAD, &after);
    stall->minflt = after.ru_minflt - before.ru_minflt;
    stall->majflt = after.ru_majflt - before.ru_majflt;
    stall->done = rc == 0;
    return rc;
}
