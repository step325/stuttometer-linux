/*
 * fake_vkprobe: prints "<name> 0x<file offset> <path>" for the driver functions behind
 * vkGetDeviceProcAddr. This is the expected answer for a capture that looks for them.
 */
#include <dlfcn.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "fake_vk.h"

static int print_offset(const char *name, uintptr_t address)
{
    char line[4096], path[4096], perms[8];
    uintptr_t start, end;
    uint64_t offset;
    FILE *maps = fopen("/proc/self/maps", "r");
    int rc = -1;

    while (maps && rc && fgets(line, sizeof(line), maps)) {
        if (sscanf(line, "%" SCNxPTR "-%" SCNxPTR " %7s %" SCNx64 " %*s %*s %4095s", &start,
                   &end, perms, &offset, path) != 5)
            continue;
        if (address < start || address >= end || !strchr(perms, 'x'))
            continue;
        printf("%s 0x%" PRIx64 " %s\n", name, (uint64_t)(address - start) + offset, path);
        rc = 0;
    }
    if (maps)
        fclose(maps);
    return rc;
}

int main(void)
{
    static const char *const names[] = { "vkQueuePresentKHR", "vkCreateGraphicsPipelines",
                                         "vkCreateComputePipelines" };
    void *library = dlopen("libvulkan.so.1", RTLD_NOW);
    vk_get_proc_addr_fn get_proc_addr;

    if (!library || !dlsym(library, "fake_present_set_us")) {
        fprintf(stderr, "fake_vkprobe: the fake libvulkan.so.1 is not loadable\n");
        return 1;
    }
    *(void **)&get_proc_addr = dlsym(library, "vkGetDeviceProcAddr");
    for (size_t i = 0; get_proc_addr && i < sizeof(names) / sizeof(*names); i++) {
        uintptr_t address = (uintptr_t)get_proc_addr(NULL, names[i]);

        if (!address || print_offset(names[i], address))
            return 1;
    }
    return get_proc_addr ? 0 : 1;
}
