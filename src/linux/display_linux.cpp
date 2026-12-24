// Refresh rate of the active display through libdrm mode queries (no DRM master
// needed). A compositor gives no PID to monitor mapping, so target_pid is unused
// and the fastest active CRTC wins, unless --refresh-hz says otherwise.
#include "linux/display_refresh.hpp"
#include "stuttometer/privilege_utils.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>

#if defined(STUTTO_HAVE_LIBDRM)
#include <fcntl.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#endif

namespace stuttometer {

using linux_impl::ActiveDisplays;

namespace {

#if defined(STUTTO_HAVE_LIBDRM)
constexpr int MAX_DRM_CARDS = 16;

double mode_refresh_hz(const drmModeModeInfo& mode) noexcept {
    if (mode.htotal == 0 || mode.vtotal == 0) return 0.0;
    double hz = (mode.clock * 1000.0) / (static_cast<double>(mode.htotal) * mode.vtotal);
    if ((mode.flags & DRM_MODE_FLAG_INTERLACE) != 0) hz *= 2.0;
    if ((mode.flags & DRM_MODE_FLAG_DBLSCAN) != 0) hz /= 2.0;
    if (mode.vscan > 1) hz /= mode.vscan;
    return hz;
}

void add_displays(int fd, ActiveDisplays& displays) noexcept {
    drmModeRes* resources = drmModeGetResources(fd);
    if (resources == nullptr) return;
    for (int i = 0; i < resources->count_crtcs; ++i) {
        drmModeCrtc* crtc = drmModeGetCrtc(fd, resources->crtcs[i]);
        if (crtc == nullptr) continue;
        if (crtc->mode_valid != 0) displays.add(mode_refresh_hz(crtc->mode));
        drmModeFreeCrtc(crtc);
    }
    drmModeFreeResources(resources);
}
#endif

std::atomic<double> g_forced_hz{0.0};

} // namespace

namespace linux_impl {

double ActiveDisplays::fastest() const noexcept {
    return count > 0 ? *std::max_element(hz.begin(), hz.begin() + count) : 0.0;
}

ActiveDisplays query_active_displays() noexcept {
    ActiveDisplays displays;
#if defined(STUTTO_HAVE_LIBDRM)
    for (int card = 0; card < MAX_DRM_CARDS; ++card) {
        char path[32];
        std::snprintf(path, sizeof(path), "/dev/dri/card%d", card);
        const int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        drmDropMaster(fd);  // opening an idle card grants master: give it back at once
        add_displays(fd, displays);
        close(fd);
    }
#endif
    return displays;
}

void force_refresh_rate(double hz) noexcept { g_forced_hz.store(hz, std::memory_order_relaxed); }

std::string describe_refresh_choice(const ActiveDisplays& displays, double forced_hz) {
    char number[32];
    const auto format = [&number](double hz) {
        std::snprintf(number, sizeof(number), "%.2f", hz);
        return std::string(number);
    };
    if (forced_hz > 0.0) return "Display refresh: " + format(forced_hz) + " Hz, as set with --refresh-hz.";
    if (displays.count == 0) return "Display refresh unknown: 60.00 Hz assumed. Set it with --refresh-hz.";
    std::string text = "Display refresh: " + format(displays.fastest()) + " Hz, ";
    if (displays.count == 1) return text + "from the only active display.";
    text += "the fastest of " + std::to_string(displays.count) + " active displays (";
    for (size_t i = 0; i < displays.count; ++i) text += (i > 0 ? ", " : "") + format(displays.hz[i]);
    return text + " Hz). If the game is on another one, set --refresh-hz.";
}

std::string describe_refresh_choice() {
    return describe_refresh_choice(query_active_displays(), g_forced_hz.load(std::memory_order_relaxed));
}

} // namespace linux_impl

DisplayRefreshInfo query_display_refresh_info(uint32_t /*target_pid*/) noexcept {
    DisplayRefreshInfo info{};
    const double forced_hz = g_forced_hz.load(std::memory_order_relaxed);
    const double hz = forced_hz > 0.0 ? forced_hz : linux_impl::query_active_displays().fastest();
    if (hz > 1.0) {
        info.refresh_rate_hz = hz;
        info.vblank_interval_ms = 1000.0 / hz;
        info.query_succeeded = true;
    }
    return info;
}

} // namespace stuttometer
