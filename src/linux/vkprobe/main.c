/*
 * stuttometer-vkprobe: prints where each installed Vulkan driver keeps the functions
 * that vkGetDeviceProcAddr hands to games.
 *
 * It loads the GPU drivers, a large body of third-party code, so it is a separate
 * program that runs without privileges. Output, one item per line, numbers in decimal:
 *
 *   stt-vkprobe 1
 *   gpu <name>
 *   site <stt_api> <st_dev> <st_ino> <file offset> <path>
 *   end
 */
#include <dlfcn.h>
#include <inttypes.h>
#include <linux/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "stt_abi.h"
#include "vk_minimal.h"

#define MAX_DEVICES 8

struct api {
	vk_get_instance_proc_addr instance_function;
	vk_get_device_proc_addr device_function;
	vk_instance instance;
	FILE *out;
};

static const struct {
	const char *name;
	enum stt_api api;
} FUNCTIONS[] = {
	{ "vkQueuePresentKHR", STT_API_VK_PRESENT },
	{ "vkCreateGraphicsPipelines", STT_API_VK_GRAPHICS_PIPELINE },
	{ "vkCreateComputePipelines", STT_API_VK_COMPUTE_PIPELINE },
};

/* The kernel's own table turns an address into file and offset, whatever the ELF layout. */
static int locate(uintptr_t address, uint64_t *offset, char *path, size_t size)
{
	FILE *maps = fopen("/proc/self/maps", "re");
	char line[4608];
	int found = 0;

	while (maps && !found && fgets(line, sizeof(line), maps)) {
		uint64_t start, end, file_offset;
		char *name = strchr(line, '/');

		if (!name || sscanf(line, "%" SCNx64 "-%" SCNx64 " %*s %" SCNx64, &start, &end, &file_offset) != 3)
			continue;
		if (address < start || address >= end)
			continue;
		name[strcspn(name, "\n")] = '\0';
		*offset = address - start + file_offset;
		found = snprintf(path, size, "%s", name) < (int)size;
	}
	if (maps)
		fclose(maps);
	return found;
}

static void print_site(FILE *out, enum stt_api api, vk_function function)
{
	uintptr_t address = (uintptr_t)function;
	char path[4096];
	struct stat info;
	uint64_t offset;

	if (!address || !locate(address, &offset, path, sizeof(path)) || stat(path, &info))
		return;
	fprintf(out, "site %d %" PRIu64 " %" PRIu64 " %" PRIu64 " %s\n", (int)api, (uint64_t)info.st_dev,
		(uint64_t)info.st_ino, offset, path);
}

static void print_name(const struct api *vk, vk_physical_device gpu)
{
	vk_get_physical_device_properties get_properties =
		(vk_get_physical_device_properties)vk->instance_function(vk->instance, "vkGetPhysicalDeviceProperties");
	union vk_physical_device_properties properties;

	if (!get_properties)
		return;
	memset(&properties, 0, sizeof(properties));
	get_properties(gpu, &properties);
	properties.head.name[sizeof(properties.head.name) - 1] = '\0';
	for (char *c = properties.head.name; *c; c++)
		if ((unsigned char)*c < 0x20 || *c == 0x7f)
			*c = '?';
	fprintf(vk->out, "gpu %s\n", properties.head.name);
}

static int probe_device(const struct api *vk, vk_physical_device gpu)
{
	static const char *const extensions[] = { "VK_KHR_swapchain" };
	const float priority = 1.0f;
	const struct vk_device_queue_create_info queue = {
		.type = VK_TYPE_DEVICE_QUEUE_CREATE_INFO, .count = 1, .priorities = &priority,
	};
	const struct vk_device_create_info info = {
		.type = VK_TYPE_DEVICE_CREATE_INFO, .queue_info_count = 1, .queue_infos = &queue,
		.extension_count = 1, .extensions = extensions,
	};
	vk_create_device create = (vk_create_device)vk->instance_function(vk->instance, "vkCreateDevice");
	vk_destroy_device destroy;
	vk_device device = NULL;

	if (!create || create(gpu, &info, NULL, &device) || !device)
		return 0;
	print_name(vk, gpu);
	for (size_t i = 0; i < sizeof(FUNCTIONS) / sizeof(FUNCTIONS[0]); i++)
		print_site(vk->out, FUNCTIONS[i].api, vk->device_function(device, FUNCTIONS[i].name));
	destroy = (vk_destroy_device)vk->device_function(device, "vkDestroyDevice");
	if (destroy)
		destroy(device, NULL);
	return 1;
}

static int create_instance(struct api *vk)
{
	static const char *const extensions[] = { "VK_KHR_surface" };
	const struct vk_application_info application = {
		.type = VK_TYPE_APPLICATION_INFO, .api_version = VK_VERSION_1_1,
	};
	const struct vk_instance_create_info info = {
		.type = VK_TYPE_INSTANCE_CREATE_INFO, .application = &application,
		.extension_count = 1, .extensions = extensions,
	};
	vk_create_instance create = (vk_create_instance)vk->instance_function(NULL, "vkCreateInstance");

	return create && !create(&info, NULL, &vk->instance) && vk->instance;
}

static int probe_all(const struct api *vk)
{
	vk_enumerate_physical_devices enumerate =
		(vk_enumerate_physical_devices)vk->instance_function(vk->instance, "vkEnumeratePhysicalDevices");
	vk_physical_device gpus[MAX_DEVICES];
	uint32_t count = MAX_DEVICES;
	int probed = 0;

	/* VK_INCOMPLETE is positive: more devices exist than we look at. */
	if (!enumerate || enumerate(vk->instance, &count, gpus) < 0)
		return 0;
	for (uint32_t i = 0; i < count && i < MAX_DEVICES; i++)
		probed += probe_device(vk, gpus[i]);
	return probed;
}

int main(void)
{
	void *loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
	struct api vk = { 0 };
	int probed;

	/* Drivers may print to stdout: keep the real one for ourselves. */
	vk.out = fdopen(dup(STDOUT_FILENO), "w");
	if (!loader || !vk.out || dup2(STDERR_FILENO, STDOUT_FILENO) < 0)
		return 1;
	*(void **)&vk.instance_function = dlsym(loader, "vkGetInstanceProcAddr");
	*(void **)&vk.device_function = dlsym(loader, "vkGetDeviceProcAddr");
	if (!vk.instance_function || !vk.device_function || !create_instance(&vk))
		return 1;
	fputs("stt-vkprobe 1\n", vk.out);
	probed = probe_all(&vk);
	fputs("end\n", vk.out);
	if (fclose(vk.out) || !probed)
		return 1;
	/* No instance teardown: exit is faster and drivers have bugs there. */
	_exit(0);
}
