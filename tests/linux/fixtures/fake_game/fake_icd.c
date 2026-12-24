/*
 * Fake Vulkan driver. Like a real one, its present and pipeline functions have no
 * exported symbol (hidden and stripped): they are only reachable through pointers.
 */
#include <string.h>
#include <time.h>

#include "fake_vk.h"
#include "present_delay.h"

#define EXPORT __attribute__((visibility("default")))

EXPORT void *fake_icd_get_proc_addr(const char *name);

static int32_t icd_queue_present(void *queue, const void *present_info)
{
    (void)queue;
    (void)present_info;
    present_delay();
    return 0; /* VK_SUCCESS */
}

static uint64_t thread_cpu_ns(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

/* Real CPU work, as a shader compilation: the thread is running, not sleeping. */
static void compile(uint32_t cpu_ms)
{
    uint64_t end = thread_cpu_ns() + (uint64_t)cpu_ms * 1000000u;
    volatile uint64_t hash = 1469598103934665603u;

    while (thread_cpu_ns() < end)
        for (int i = 0; i < 20000; i++)
            hash = (hash ^ (uint64_t)i) * 1099511628211u;
}

static int32_t icd_create_graphics_pipelines(void *device, void *cache, uint32_t count,
                                             const void *infos, const void *allocator,
                                             void *pipelines)
{
    (void)device, (void)cache, (void)allocator, (void)pipelines;
    if (count && infos)
        compile(*(const uint32_t *)infos);
    return 0;
}

/* Kept distinct from the graphics one so that the compiler cannot merge them. */
static int32_t icd_create_compute_pipelines(void *device, void *cache, uint32_t count,
                                            const void *infos, const void *allocator,
                                            void *pipelines)
{
    (void)device, (void)cache, (void)allocator, (void)pipelines;
    for (uint32_t i = 0; infos && i < count; i++)
        compile(((const uint32_t *)infos)[i]);
    return 0;
}

void *fake_icd_get_proc_addr(const char *name)
{
    if (!strcmp(name, "vkQueuePresentKHR"))
        return (void *)icd_queue_present;
    if (!strcmp(name, "vkCreateGraphicsPipelines"))
        return (void *)icd_create_graphics_pipelines;
    if (!strcmp(name, "vkCreateComputePipelines"))
        return (void *)icd_create_compute_pipelines;
    return NULL;
}
