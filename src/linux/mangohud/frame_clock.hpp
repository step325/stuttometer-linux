#pragma once

// Places the times of a MangoHud log on CLOCK_MONOTONIC. The log counts from a start that it does not
// tell. A row is always read after it was written, so "read at" minus "elapsed" is never earlier than
// the start, and the smallest difference seen is the best estimate. Both sides use the same clock, so
// the estimate does not drift: it only improves.

#include <algorithm>
#include <cstdint>

namespace stuttometer::linux_port {

class FrameClock {
public:
    // Rows until the estimate is used. Reading every 5 ms leaves an error of about 0.05 ms, 0.3 ms at worst.
    static constexpr uint32_t CALIBRATION_ROWS = 64;

    // Only for rows written after the reader started: the reading time of older ones means nothing.
    // elapsed_ns must not exceed read_ns.
    void observe(uint64_t elapsed_ns, uint64_t read_ns) noexcept {
        start_ns_ = std::min(start_ns_, read_ns - elapsed_ns);
        if (rows_ < CALIBRATION_ROWS) ++rows_;
    }
    bool is_ready() const noexcept { return rows_ == CALIBRATION_ROWS; }
    uint64_t to_monotonic(uint64_t elapsed_ns) const noexcept { return start_ns_ + elapsed_ns; }

private:
    uint64_t start_ns_{UINT64_MAX};
    uint32_t rows_{0};
};

} // namespace stuttometer::linux_port
