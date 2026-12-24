#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "target.h"

/* Process state letter from /proc/<pid>/stat, or 0 if the process is gone. */
char target_state(int pid)
{
    char path[64], line[512], *end;
    FILE *file;
    char state = 0;

    snprintf(path, sizeof(path), "/proc/%d/stat", pid);
    file = fopen(path, "r");
    if (!file)
        return 0;
    if (fgets(line, sizeof(line), file) && (end = strrchr(line, ')')) && end[1] == ' ')
        state = end[2];
    fclose(file);
    return state;
}

int wait_until_stopped(int pid)
{
    for (int i = 0; i < 1000; i++) {
        char state = target_state(pid);

        if (state == 'T' || state == 't')
            return 0;
        if (!state || state == 'Z')
            return -1;
        usleep(10000);
    }
    return -1;
}

/* Full path of the first mapping whose file name is exactly `name`. */
int find_mapped_file(int pid, const char *name, char *path, size_t size)
{
    char maps[64], line[4096];
    FILE *file;
    int rc = -1;

    snprintf(maps, sizeof(maps), "/proc/%d/maps", pid);
    file = fopen(maps, "r");
    if (!file)
        return -1;
    while (rc && fgets(line, sizeof(line), file)) {
        char *start = strchr(line, '/');
        const char *base;

        if (!start)
            continue;
        start[strcspn(start, "\n")] = '\0';
        base = strrchr(start, '/') + 1;
        if (!strcmp(base, name) && (size_t)snprintf(path, size, "%s", start) < size)
            rc = 0;
    }
    fclose(file);
    return rc;
}
