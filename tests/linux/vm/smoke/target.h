/* The traced process: its state and the files it mapped. */
#ifndef SMOKE_TARGET_H
#define SMOKE_TARGET_H

#include <stddef.h>

char target_state(int pid);
int wait_until_stopped(int pid);
int find_mapped_file(int pid, const char *name, char *path, size_t size);

#endif
