/*
 * The few Vulkan declarations the driver probe needs, so that the build does not
 * depend on the Vulkan headers. Layouts and values follow the Vulkan 1.0 ABI, which
 * is frozen.
 */
#ifndef VK_MINIMAL_H
#define VK_MINIMAL_H

#include <stdint.h>

typedef struct vk_instance *vk_instance;
typedef struct vk_physical_device *vk_physical_device;
typedef struct vk_device *vk_device;
typedef void (*vk_function)(void);

enum {
	VK_TYPE_APPLICATION_INFO = 0,
	VK_TYPE_INSTANCE_CREATE_INFO = 1,
	VK_TYPE_DEVICE_QUEUE_CREATE_INFO = 2,
	VK_TYPE_DEVICE_CREATE_INFO = 3,
};

#define VK_VERSION_1_1 ((1u << 22) | (1u << 12))

struct vk_application_info {
	int32_t type;
	const void *next;
	const char *application_name;
	uint32_t application_version;
	const char *engine_name;
	uint32_t engine_version;
	uint32_t api_version;
};

struct vk_instance_create_info {
	int32_t type;
	const void *next;
	uint32_t flags;
	const struct vk_application_info *application;
	uint32_t layer_count;
	const char *const *layers;
	uint32_t extension_count;
	const char *const *extensions;
};

struct vk_device_queue_create_info {
	int32_t type;
	const void *next;
	uint32_t flags;
	uint32_t family;
	uint32_t count;
	const float *priorities;
};

struct vk_device_create_info {
	int32_t type;
	const void *next;
	uint32_t flags;
	uint32_t queue_info_count;
	const struct vk_device_queue_create_info *queue_infos;
	uint32_t layer_count;
	const char *const *layers;
	uint32_t extension_count;
	const char *const *extensions;
	const void *features;
};

/* VkPhysicalDeviceProperties: only the name matters; the buffer is larger than the struct. */
union vk_physical_device_properties {
	struct {
		uint32_t ids[5];
		char name[256];
	} head;
	uint64_t storage[256];
};

typedef vk_function (*vk_get_instance_proc_addr)(vk_instance, const char *);
typedef vk_function (*vk_get_device_proc_addr)(vk_device, const char *);
typedef int32_t (*vk_create_instance)(const struct vk_instance_create_info *, const void *, vk_instance *);
typedef int32_t (*vk_enumerate_physical_devices)(vk_instance, uint32_t *, vk_physical_device *);
typedef void (*vk_get_physical_device_properties)(vk_physical_device, union vk_physical_device_properties *);
typedef int32_t (*vk_create_device)(vk_physical_device, const struct vk_device_create_info *, const void *,
				    vk_device *);
typedef void (*vk_destroy_device)(vk_device, const void *);
typedef void (*vk_destroy_instance)(vk_instance, const void *);

#endif /* VK_MINIMAL_H */
