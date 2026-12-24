/* The graphics API of the game, reached through the fake libraries. */
#ifndef FAKE_API_H
#define FAKE_API_H

#include <stdint.h>

enum present_via { VIA_EXPORT, VIA_PROCADDR, VIA_MIXED };

extern const char *const via_names[];

int api_load(const char *api, unsigned present_us);
/* vkGetDeviceProcAddr: what a game does at device creation. No-op for egl and glx. */
int api_resolve(void);
void api_present(int via);
int api_create_pipelines(int compute, int use_export, uint32_t cpu_ms);
int api_is_vulkan(void);

#endif
