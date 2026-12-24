#pragma once

// Where the frame times of a capture come from. Set once by --frame-source, before the capture.

#include <atomic>
#include <cstdint>

namespace stuttometer::linux_port {

enum class FrameSource : uint8_t {
    PROBE,         // uprobes on the graphics driver code mapped in the game
    MANGOHUD_LOG,  // the log that MangoHud writes: the game is not touched, pipelines are not seen
};

inline std::atomic<FrameSource> g_frame_source{FrameSource::PROBE};

inline FrameSource selected_frame_source() noexcept { return g_frame_source.load(std::memory_order_relaxed); }
inline void select_frame_source(FrameSource source) noexcept { g_frame_source.store(source, std::memory_order_relaxed); }

} // namespace stuttometer::linux_port
