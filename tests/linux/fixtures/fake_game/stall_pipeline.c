/* Pipeline compilation: on the render thread, or on a worker the render thread awaits. */
#include <pthread.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "api.h"
#include "game.h"

static void *compile(void *arg)
{
    struct stall *stall = arg;
    uint64_t start = now_ns(CLOCK_THREAD_CPUTIME_ID);

    stall->compile_tid = (int)syscall(SYS_gettid);
    stall->compile_failed = api_create_pipelines(stall->compute, stall->use_export,
                                                 (uint32_t)stall->value) != 0;
    stall->compile_cpu_ns = now_ns(CLOCK_THREAD_CPUTIME_ID) - start;
    return NULL;
}

int stall_pipeline(struct stall *stall)
{
    pthread_t worker;

    if (!stall->worker)
        compile(stall);
    else if (pthread_create(&worker, NULL, compile, stall) || pthread_join(worker, NULL))
        return -1;
    return stall->compile_failed ? -1 : 0;
}
