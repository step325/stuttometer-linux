/* Writes the ground truth as JSON. Strings are fixed names: no escaping needed. */
#include <inttypes.h>
#include <stdio.h>
#include <unistd.h>

#include "api.h"
#include "game.h"

static void write_stall(FILE *file, const struct stall *s, int first)
{
    fprintf(file,
            "%s\n    {\"type\": \"%s\", \"requested_at_ms\": %ld, \"value\": %ld, "
            "\"frame\": %zu, \"start_ns\": %" PRIu64 ", \"end_ns\": %" PRIu64 ", "
            "\"duration_ms\": %.3f, \"cpu_ms\": %.3f, \"minflt\": %ld, \"majflt\": %ld, "
            "\"cpu\": %d, \"rt\": %d, \"direct_io\": %d",
            first ? "" : ",", stall_names[s->kind], s->at_ms, s->value, s->frame, s->start_ns,
            s->end_ns, (double)(s->end_ns - s->start_ns) / 1e6, (double)s->cpu_ns / 1e6,
            s->minflt, s->majflt, s->cpu, s->rt_used, s->direct_io);
    if (s->kind == STALL_PIPELINE)
        fprintf(file,
                ", \"compute\": %d, \"worker\": %d, \"export\": %d, "
                "\"compile_tid\": %d, \"compile_cpu_ms\": %.3f",
                s->compute, s->worker, s->use_export, s->compile_tid,
                (double)s->compile_cpu_ns / 1e6);
    fputc('}', file);
}

int write_truth(const struct options *opts, const struct result *result)
{
    FILE *file = fopen(opts->out, "w");
    int first = 1, failed;

    if (!file)
        return -1;
    fprintf(file, "{\n  \"api\": \"%s\", \"pid\": %d, \"present_tid\": %d,\n", opts->api,
            (int)getpid(), result->present_tid);
    fprintf(file, "  \"fps\": %.3f, \"present_us\": %u, \"start_ns\": %" PRIu64 ",\n",
            opts->fps, opts->present_us, result->start_ns);
    fprintf(file, "  \"stalls\": [");
    for (size_t i = 0; i < opts->stall_count; i++) {
        if (!opts->stalls[i].done)
            continue;
        write_stall(file, &opts->stalls[i], first);
        first = 0;
    }
    fprintf(file, "],\n  \"frames\": [");
    for (size_t i = 0; i < result->frame_count; i++)
        fprintf(file,
                "%s\n    {\"t_before_ns\": %" PRIu64 ", \"t_after_ns\": %" PRIu64
                ", \"via\": \"%s\"}",
                i ? "," : "", result->frames[i].before_ns, result->frames[i].after_ns,
                via_names[result->frames[i].via]);
    fprintf(file, "]\n}\n");
    failed = ferror(file);
    return fclose(file) || failed ? -1 : 0;
}
