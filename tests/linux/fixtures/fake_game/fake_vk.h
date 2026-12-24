/* The Vulkan shapes shared by the fake loader, the fake driver and their users. */
#ifndef FAKE_VK_H
#define FAKE_VK_H

#include <stdint.h>

typedef int32_t (*vk_present_fn)(void *queue, const void *present_info);
/* Same argument order as vkCreateGraphicsPipelines and vkCreateComputePipelines.
 * The fake create_infos points to one uint32_t: the CPU time to burn, in ms. */
typedef int32_t (*vk_pipelines_fn)(void *device, void *cache, uint32_t create_info_count,
                                   const void *create_infos, const void *allocator,
                                   void *pipelines);
typedef void *(*vk_get_proc_addr_fn)(void *device, const char *name);

#endif
