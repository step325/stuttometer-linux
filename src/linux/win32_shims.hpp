#pragma once

// Linux equivalents of the few Win32 / MSVC CRT calls used by otherwise portable
// upstream sources, so their call sites stay untouched.

#include <cstdint>
#include <ctime>

// Monotonic milliseconds, same contract as the Win32 function.
inline uint64_t GetTickCount64() noexcept {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL + static_cast<uint64_t>(ts.tv_nsec) / 1000000ULL;
}

// MSVC argument order (destination first). Returns 0 on success.
inline int gmtime_s(std::tm* out, const std::time_t* time) noexcept {
    return gmtime_r(time, out) != nullptr ? 0 : 1;
}
