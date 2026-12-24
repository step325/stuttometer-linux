/*
 * A configurable duration for the present call, shared by the fake libraries. For Vulkan
 * it lives in the driver: dlsym on the fake libvulkan.so.1 finds it in its dependency.
 */
#include <errno.h>
#include <time.h>

static unsigned present_delay_us;

__attribute__((visibility("default"))) void fake_present_set_us(unsigned us);

void fake_present_set_us(unsigned us)
{
    present_delay_us = us;
}

static void present_delay(void)
{
    struct timespec left = {
        .tv_sec = present_delay_us / 1000000u,
        .tv_nsec = (long)(present_delay_us % 1000000u) * 1000L,
    };

    if (!present_delay_us)
        return;
    while (nanosleep(&left, &left) == -1 && errno == EINTR)
        ;
}
