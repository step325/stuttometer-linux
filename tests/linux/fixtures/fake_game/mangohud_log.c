/*
 * Writes the log that MangoHud 0.8.4 writes, in the same way: one line for each present, before the present
 * is passed on, and one write() for each line. Other values than the times are constant.
 */
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "game.h"

#define LOG_START_NS 1000000000u /* autostart_log=1 */

static int log_fd = -1;
static uint64_t first_ns, start_ns, last_ns;

static int write_text(const char *text)
{
    size_t length = strlen(text);

    return write(log_fd, text, length) == (ssize_t)length ? 0 : -1;
}

static int open_log(const char *dir)
{
    char path[512];

    snprintf(path, sizeof(path), "%s/fake_game_2026-12-24_13-50-56.csv", dir);
    log_fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (log_fd < 0)
        return -1;
    return write_text("os,cpu,gpu,ram,kernel,driver,cpuscheduler\n") || write_text("Linux,CPU,GPU,1,6.6,,performance\n")
           || write_text("fps,frametime,cpu_load,cpu_power,gpu_load,cpu_temp,gpu_temp,gpu_core_clock,gpu_mem_clock,"
                         "gpu_vram_used,gpu_power,ram_used,swap_used,process_rss,cpu_mhz,elapsed\n")
               ? -1 : 0;
}

int mangohud_log_present(const char *dir)
{
    uint64_t now = now_ns(CLOCK_MONOTONIC), previous = last_ns;
    double frametime_ms = (double)(now - previous) / 1e6;
    char row[256];

    if (!dir)
        return 0;
    last_ns = now;
    if (!first_ns)
        first_ns = now;
    if (now - first_ns < LOG_START_NS)
        return 0;
    if (log_fd < 0) {
        start_ns = now;
        if (open_log(dir))
            return -1;
    }
    snprintf(row, sizeof(row), "%g,%g,98.9117,0,0,74,43,600,3000,0.0195465,43,20.1479,24.0596,0,4811,%" PRIu64 "\n",
             1000 / frametime_ms, frametime_ms, now_ns(CLOCK_MONOTONIC) - start_ns);
    return write_text(row);
}
