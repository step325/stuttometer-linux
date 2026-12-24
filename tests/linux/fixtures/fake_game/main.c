/*
 * Deterministic fake game: presents at a fixed cadence and injects stalls.
 *
 * fake_game [--api vulkan|egl|glx] [--fps N] [--duration-s S] [--present-us N]
 *           [--threads] [--stall TYPE@AT_MS:VALUE[:k=v]] [--scenario FILE]
 *           [--disk-dir DIR] [--wait-stop] [--out truth.json]
 *           [--present-via export|procaddr|mixed] [--mangohud-log DIR]
 *           [--load-late LIBRARY@MS]
 */
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "api.h"
#include "game.h"

struct game {
    struct options opts;
    struct result result;
    int status;
};

uint64_t now_ns(clockid_t clock)
{
    struct timespec ts;

    clock_gettime(clock, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

static void sleep_until(uint64_t deadline)
{
    struct timespec ts = { (time_t)(deadline / 1000000000u), (long)(deadline % 1000000000u) };

    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL))
        ;
}

static int run_due_stalls(struct game *game)
{
    uint64_t elapsed_ms = (now_ns(CLOCK_MONOTONIC) - game->result.start_ns) / 1000000u;

    for (size_t i = 0; i < game->opts.stall_count; i++) {
        struct stall *stall = &game->opts.stalls[i];

        if (stall->done || elapsed_ms < (uint64_t)stall->at_ms)
            continue;
        stall->frame = game->result.frame_count;
        if (stall_run(stall, game->opts.disk_dir)) {
            fprintf(stderr, "fake_game: %s failed\n", stall_names[stall->kind]);
            return -1;
        }
    }
    return 0;
}

static int load_late_library(struct options *opts, uint64_t start_ns)
{
    if (!opts->late_library || now_ns(CLOCK_MONOTONIC) - start_ns < (uint64_t)opts->late_ms * 1000000u)
        return 0;
    if (!dlopen(opts->late_library, RTLD_NOW))
        return -1;
    opts->late_library = NULL;
    return 0;
}

static void *render(void *arg)
{
    struct game *game = arg;
    struct result *result = &game->result;
    uint64_t period = (uint64_t)(1e9 / game->opts.fps);
    uint64_t end, next;

    /* After --wait-stop, so that an attached tracer sees vkGetDeviceProcAddr. */
    if (api_resolve()) {
        game->status = 1;
        return NULL;
    }
    if (game->opts.thread)
        pthread_setname_np(pthread_self(), "dxvk-present");
    result->present_tid = (int)syscall(SYS_gettid);
    next = result->start_ns = now_ns(CLOCK_MONOTONIC);
    end = next + (uint64_t)(game->opts.duration_s * 1e9);
    while (next < end && result->frame_count < result->frame_capacity) {
        struct frame *frame = &result->frames[result->frame_count];

        if (run_due_stalls(game) || load_late_library(&game->opts, result->start_ns)) {
            game->status = 1;
            break;
        }
        sleep_until(next);
        frame->before_ns = now_ns(CLOCK_MONOTONIC);
        frame->via = game->opts.via == VIA_MIXED ? (int)(result->frame_count % 2)
                                                 : game->opts.via;
        if (mangohud_log_present(game->opts.mangohud_dir))
            game->status = 1;
        api_present(frame->via);
        frame->after_ns = now_ns(CLOCK_MONOTONIC);
        result->frame_count++;
        /* After a late frame restart the cadence: no catch-up burst. */
        next = (frame->before_ns > next + period / 2 ? frame->before_ns : next) + period;
    }
    return NULL;
}

static int setup(struct game *game)
{
    struct result *result = &game->result;

    result->frame_capacity = (size_t)(game->opts.duration_s * game->opts.fps) + 2;
    result->frames = calloc(result->frame_capacity, sizeof(*result->frames));
    if (!result->frames || api_load(game->opts.api, game->opts.present_us))
        return -1;
    for (size_t i = 0; i < game->opts.stall_count; i++)
        if (stall_prepare(&game->opts.stalls[i], game->opts.disk_dir))
            return -1;
    return 0;
}

int main(int argc, char **argv)
{
    static struct game game = { .opts = { .api = "vulkan", .out = "truth.json",
                                          .disk_dir = ".", .fps = 60, .duration_s = 2 } };
    pthread_t thread;

    if (parse_options(&game.opts, argc, argv)) {
        fprintf(stderr, "fake_game: invalid arguments (see the header of main.c)\n");
        return 2;
    }
    if (setup(&game)) {
        fprintf(stderr, "fake_game: setup failed (fake libraries, memory or disk dir)\n");
        return 1;
    }
    if (game.opts.wait_stop)
        raise(SIGSTOP); /* a tracer attaches, then sends SIGCONT */
    if (!game.opts.thread)
        render(&game);
    else if (pthread_create(&thread, NULL, render, &game) || pthread_join(thread, NULL))
        return 1;
    if (write_truth(&game.opts, &game.result)) {
        fprintf(stderr, "fake_game: cannot write %s\n", game.opts.out);
        return 1;
    }
    free(game.result.frames);
    return game.status;
}
