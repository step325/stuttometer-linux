#include <dlfcn.h>
#include <string.h>

#include "api.h"
#include "fake_vk.h"

const char *const via_names[] = { "export", "procaddr", "mixed" };

static void *library;
static vk_get_proc_addr_fn get_proc_addr;
static vk_present_fn vk_present[2]; /* by VIA_EXPORT and VIA_PROCADDR */
static vk_pipelines_fn vk_graphics[2], vk_compute[2];
static unsigned (*egl_swap)(void *, void *);
static void (*glx_swap)(void *, unsigned long);

static int bind(void *slot, const char *symbol)
{
    *(void **)slot = dlsym(library, symbol);
    return *(void **)slot ? 0 : -1;
}

static int load_vulkan(void)
{
    return bind(&get_proc_addr, "vkGetDeviceProcAddr")
           || bind(&vk_present[VIA_EXPORT], "vkQueuePresentKHR")
           || bind(&vk_graphics[VIA_EXPORT], "vkCreateGraphicsPipelines")
           || bind(&vk_compute[VIA_EXPORT], "vkCreateComputePipelines");
}

static int open_library(const char *soname, unsigned present_us)
{
    void (*set_us)(unsigned);

    library = dlopen(soname, RTLD_NOW);
    if (!library || bind(&set_us, "fake_present_set_us")) /* never call a real library */
        return -1;
    set_us(present_us);
    return 0;
}

int api_load(const char *api, unsigned present_us)
{
    if (!strcmp(api, "vulkan"))
        return open_library("libvulkan.so.1", present_us) || load_vulkan() ? -1 : 0;
    if (!strcmp(api, "egl"))
        return open_library("libEGL.so.1", present_us) || bind(&egl_swap, "eglSwapBuffers")
                   ? -1
                   : 0;
    if (!strcmp(api, "glx"))
        return open_library("libGL.so.1", present_us) || bind(&glx_swap, "glXSwapBuffers")
                   ? -1
                   : 0;
    return -1;
}

int api_is_vulkan(void)
{
    return get_proc_addr != NULL;
}

static void *driver_function(const char *name)
{
    return get_proc_addr(NULL, name);
}

int api_resolve(void)
{
    if (!api_is_vulkan())
        return 0;
    vk_present[VIA_PROCADDR] = (vk_present_fn)driver_function("vkQueuePresentKHR");
    vk_graphics[VIA_PROCADDR] = (vk_pipelines_fn)driver_function("vkCreateGraphicsPipelines");
    vk_compute[VIA_PROCADDR] = (vk_pipelines_fn)driver_function("vkCreateComputePipelines");
    return vk_present[VIA_PROCADDR] && vk_graphics[VIA_PROCADDR] && vk_compute[VIA_PROCADDR]
               ? 0
               : -1;
}

void api_present(int via)
{
    if (egl_swap)
        egl_swap(NULL, NULL);
    else if (glx_swap)
        glx_swap(NULL, 0);
    else
        vk_present[via](NULL, NULL);
}

int api_create_pipelines(int compute, int use_export, uint32_t cpu_ms)
{
    int via = use_export ? VIA_EXPORT : VIA_PROCADDR;
    vk_pipelines_fn create = compute ? vk_compute[via] : vk_graphics[via];

    return create(NULL, NULL, 1, &cpu_ms, NULL, NULL);
}
