/*
 * Stand-in for libvulkan.so.1. vkGetDeviceProcAddr hands out the driver's internal
 * functions; the exports are trampolines into the same functions.
 *
 * The two trampoline shapes of real loaders and layers are both reproduced: present
 * is a tail jump (the driver is entered with the same stack pointer), pipeline
 * creation is a real call (the driver runs on a lower stack address).
 */
#include <stddef.h>

#include "fake_vk.h"

void *fake_icd_get_proc_addr(const char *name);

void *vkGetDeviceProcAddr(void *device, const char *name);
int32_t vkQueuePresentKHR(void *queue, const void *present_info);
int32_t vkCreateGraphicsPipelines(void *device, void *cache, uint32_t count, const void *infos,
                                  const void *allocator, void *pipelines);
int32_t vkCreateComputePipelines(void *device, void *cache, uint32_t count, const void *infos,
                                 const void *allocator, void *pipelines);

static vk_present_fn driver_present;
static vk_pipelines_fn driver_graphics, driver_compute;

__attribute__((constructor)) static void load_dispatch(void)
{
    driver_present = (vk_present_fn)fake_icd_get_proc_addr("vkQueuePresentKHR");
    driver_graphics = (vk_pipelines_fn)fake_icd_get_proc_addr("vkCreateGraphicsPipelines");
    driver_compute = (vk_pipelines_fn)fake_icd_get_proc_addr("vkCreateComputePipelines");
}

void *vkGetDeviceProcAddr(void *device, const char *name)
{
    (void)device;
    return name ? fake_icd_get_proc_addr(name) : NULL;
}

int32_t vkQueuePresentKHR(void *queue, const void *present_info)
{
    return driver_present(queue, present_info); /* compiled to a tail jump */
}

int32_t vkCreateGraphicsPipelines(void *device, void *cache, uint32_t count, const void *infos,
                                  const void *allocator, void *pipelines)
{
    volatile int32_t result; /* prevents the tail call */

    result = driver_graphics(device, cache, count, infos, allocator, pipelines);
    return result;
}

int32_t vkCreateComputePipelines(void *device, void *cache, uint32_t count, const void *infos,
                                 const void *allocator, void *pipelines)
{
    volatile int32_t result;

    result = driver_compute(device, cache, count, infos, allocator, pipelines);
    return result;
}
