/*
 * CPU contention: hog threads and the render thread all stay runnable until the
 * same deadline, so the render thread is preempted while it has work to do.
 */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <unistd.h>

#include "game.h"

static void *spin_until(void *deadline)
{
    while (now_ns(CLOCK_MONOTONIC) < *(const uint64_t *)deadline)
        ;
    return NULL;
}

static int start_hog(pthread_t *thread, struct stall *stall, uint64_t *deadline)
{
    struct sched_param param = { .sched_priority = 10 };
    pthread_attr_t attr;
    cpu_set_t set;
    int rc;

    pthread_attr_init(&attr);
    if (stall->cpu >= 0) {
        CPU_ZERO(&set);
        CPU_SET(stall->cpu, &set);
        pthread_attr_setaffinity_np(&attr, sizeof(set), &set);
    }
    if (stall->rt_used) {
        pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
        pthread_attr_setschedpolicy(&attr, SCHED_FIFO);
        pthread_attr_setschedparam(&attr, &param);
    }
    rc = pthread_create(thread, &attr, spin_until, deadline);
    if (rc == EPERM && stall->rt_used) {
        /* SCHED_FIFO needs root: fall back to a normal thread. */
        stall->rt_used = 0;
        pthread_attr_setinheritsched(&attr, PTHREAD_INHERIT_SCHED);
        rc = pthread_create(thread, &attr, spin_until, deadline);
    }
    pthread_attr_destroy(&attr);
    return rc;
}

int stall_cpu(struct stall *stall)
{
    uint64_t deadline = now_ns(CLOCK_MONOTONIC) + (uint64_t)stall->value * 1000000u;
    int count = stall->threads ? stall->threads : 2 * (int)sysconf(_SC_NPROCESSORS_ONLN);
    pthread_t *hogs = calloc((size_t)count, sizeof(*hogs));
    cpu_set_t previous, pinned;
    int started = 0, rc = hogs ? 0 : -1;

    if (!rc && stall->cpu >= 0) {
        CPU_ZERO(&pinned);
        CPU_SET(stall->cpu, &pinned);
        if (sched_getaffinity(0, sizeof(previous), &previous)
            || sched_setaffinity(0, sizeof(pinned), &pinned))
            rc = -1;
    }
    stall->rt_used = stall->rt;
    while (!rc && started < count) {
        rc = start_hog(&hogs[started], stall, &deadline) ? -1 : 0;
        started += !rc;
    }
    spin_until(&deadline);
    while (started > 0)
        pthread_join(hogs[--started], NULL);
    if (!rc && stall->cpu >= 0)
        sched_setaffinity(0, sizeof(previous), &previous);
    free(hogs);
    return rc;
}
