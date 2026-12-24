/* Command line and scenario parsing, with strict validation. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api.h"
#include "game.h"

const char *const stall_names[STALL_KINDS] = {
    "stall-sleep", "stall-cpu", "stall-disk", "stall-pagefault", "stall-alloc",
    "stall-pipeline",
};

static int parse_long(const char *text, long min, long max, long *value)
{
    char *end;
    long parsed;

    if (!text || !*text)
        return -1;
    parsed = strtol(text, &end, 10);
    if (*end || parsed < min || parsed > max)
        return -1;
    *value = parsed;
    return 0;
}

static int parse_extra(struct stall *stall, char *extra)
{
    char *value = strchr(extra, '=');
    long parsed;

    if (!value)
        return -1;
    *value++ = '\0';
    if (parse_long(value, 0, 1023, &parsed))
        return -1;
    if (stall->kind == STALL_CPU && !strcmp(extra, "threads") && parsed > 0)
        stall->threads = (int)parsed;
    else if (stall->kind == STALL_CPU && !strcmp(extra, "cpu"))
        stall->cpu = (int)parsed;
    else if (stall->kind == STALL_CPU && !strcmp(extra, "rt"))
        stall->rt = parsed != 0;
    else if (stall->kind == STALL_PAGEFAULT && !strcmp(extra, "major"))
        stall->major = parsed != 0;
    else if (stall->kind == STALL_PIPELINE && !strcmp(extra, "compute"))
        stall->compute = parsed != 0;
    else if (stall->kind == STALL_PIPELINE && !strcmp(extra, "worker"))
        stall->worker = parsed != 0;
    else if (stall->kind == STALL_PIPELINE && !strcmp(extra, "export"))
        stall->use_export = parsed != 0;
    else
        return -1;
    return 0;
}

/* TYPE@AT_MS:VALUE[:key=N]... */
static int parse_stall(struct options *opts, char *spec)
{
    struct stall stall = { .cpu = -1, .fd = -1 };
    char *save = NULL;
    char *name = strtok_r(spec, "@", &save);
    char *field;
    int kind = 0;

    while (name && kind < STALL_KINDS && strcmp(name, stall_names[kind]))
        kind++;
    if (!name || kind == STALL_KINDS || opts->stall_count == MAX_STALLS)
        return -1;
    stall.kind = (enum stall_kind)kind;
    if (parse_long(strtok_r(NULL, ":", &save), 0, 3600000, &stall.at_ms))
        return -1;
    if (parse_long(strtok_r(NULL, ":", &save), 1, 65536, &stall.value))
        return -1;
    while ((field = strtok_r(NULL, ":", &save)))
        if (parse_extra(&stall, field))
            return -1;
    opts->stalls[opts->stall_count++] = stall;
    return 0;
}

static int parse_scenario(struct options *opts, const char *path)
{
    char line[256];
    FILE *file = fopen(path, "r");
    int rc = 0;

    if (!file)
        return -1;
    while (!rc && fgets(line, sizeof(line), file)) {
        line[strcspn(line, " \t\r\n#")] = '\0';
        if (line[0])
            rc = parse_stall(opts, line);
    }
    fclose(file);
    return rc;
}

static int parse_via(struct options *opts, const char *value)
{
    for (int via = VIA_EXPORT; via <= VIA_MIXED; via++) {
        if (!strcmp(value, via_names[via])) {
            opts->via = via;
            return 0;
        }
    }
    return -1;
}

/* vkGetDeviceProcAddr and pipelines exist only for Vulkan. */
static int check_vulkan_only(const struct options *opts)
{
    if (!strcmp(opts->api, "vulkan"))
        return 0;
    if (opts->via != VIA_EXPORT)
        return -1;
    for (size_t i = 0; i < opts->stall_count; i++)
        if (opts->stalls[i].kind == STALL_PIPELINE)
            return -1;
    return 0;
}

static int parse_late_library(struct options *opts, char *value)
{
    char *at = strrchr(value, '@');

    if (!at)
        return -1;
    *at = '\0';
    opts->late_library = value;
    return parse_long(at + 1, 0, 3600000, &opts->late_ms);
}

static int parse_valued(struct options *opts, const char *name, char *value)
{
    long number;

    if (!strcmp(name, "--api"))
        opts->api = value;
    else if (!strcmp(name, "--present-via"))
        return parse_via(opts, value);
    else if (!strcmp(name, "--out"))
        opts->out = value;
    else if (!strcmp(name, "--disk-dir"))
        opts->disk_dir = value;
    else if (!strcmp(name, "--mangohud-log"))
        opts->mangohud_dir = value;
    else if (!strcmp(name, "--load-late"))
        return parse_late_library(opts, value);
    else if (!strcmp(name, "--fps"))
        opts->fps = atof(value);
    else if (!strcmp(name, "--duration-s"))
        opts->duration_s = atof(value);
    else if (!strcmp(name, "--present-us") && !parse_long(value, 0, 1000000, &number))
        opts->present_us = (unsigned)number;
    else if (!strcmp(name, "--stall"))
        return parse_stall(opts, value);
    else if (!strcmp(name, "--scenario"))
        return parse_scenario(opts, value);
    else
        return -1;
    return 0;
}

int parse_options(struct options *opts, int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--threads"))
            opts->thread = 1;
        else if (!strcmp(argv[i], "--wait-stop"))
            opts->wait_stop = 1;
        else if (i + 1 >= argc || parse_valued(opts, argv[i], argv[i + 1]))
            return -1;
        else
            i++;
    }
    if (!(opts->fps >= 1 && opts->fps <= 1000))
        return -1;
    if (!(opts->duration_s > 0 && opts->duration_s <= 3600))
        return -1;
    return check_vulkan_only(opts);
}
