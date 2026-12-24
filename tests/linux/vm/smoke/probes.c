#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <bpf/libbpf.h>

#include "probes.h"
#include "smoke.h"
#include "target.h"

struct probe {
    int slot;
    char library[256];
    char symbol[128]; /* empty when the offset is given */
    unsigned long long offset;
};

static int parse_probe(const char *spec, struct probe *probe)
{
    char slot[16], where[256], *end;

    memset(probe, 0, sizeof(*probe));
    if (sscanf(spec, "%15[^:]:%255s", slot, where) != 2)
        return -1;
    probe->slot = strcmp(slot, "pipeline") ? SMOKE_PRESENT : SMOKE_PIPELINE;
    if (probe->slot == SMOKE_PRESENT && strcmp(slot, "present"))
        return -1;
    if (sscanf(where, "%255[^@]@%llx", probe->library, &probe->offset) == 2)
        return probe->offset ? 0 : -1;
    if (sscanf(where, "%255[^:]:%127s", probe->library, probe->symbol) != 2)
        return -1;
    end = strchr(probe->symbol, ':');
    return end ? -1 : 0;
}

static struct bpf_link *attach_one(struct bpf_program *program, const char *path,
                                   const struct probe *probe, bool ret, int index)
{
    LIBBPF_OPTS(bpf_uprobe_opts, opts, .retprobe = ret);

    opts.bpf_cookie = (unsigned long long)index << 8 | (unsigned int)probe->slot;
    if (probe->symbol[0])
        opts.func_name = probe->symbol;
    return bpf_program__attach_uprobe_opts(program, -1, path, probe->offset, &opts);
}

int attach_probe(struct smoke_bpf *skel, int pid, const char *spec, int index)
{
    struct probe probe;
    char path[4096];

    if (parse_probe(spec, &probe)
        || find_mapped_file(pid, probe.library, path, sizeof(path))) {
        fprintf(stderr, "smoke_probe: bad probe or library not mapped: %s\n", spec);
        return -1;
    }
    /* The links live until the process exits. */
    if (!attach_one(skel->progs.on_entry, path, &probe, false, index)
        || !attach_one(skel->progs.on_return, path, &probe, true, index)) {
        fprintf(stderr, "smoke_probe: cannot attach %s\n", spec);
        return -1;
    }
    return 0;
}
