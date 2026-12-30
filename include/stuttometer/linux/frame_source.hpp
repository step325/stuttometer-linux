#pragma once

// Where the frame times of a capture come from. Set once by --frame-source, before the capture.

#include <atomic>
#include <cstdint>

namespace stuttometer::linux_port {

enum class FrameSource : uint8_t {
    PROBE,         // uprobes on the graphics driver code mapped in the game
    MANGOHUD_LOG,  // the log that MangoHud writes: the game is not touched, pipelines are not seen
    KERNEL,        // requests to the graphics driver in the kernel: the game is not touched, pipelines are not seen
};

inline std::atomic<FrameSource> g_frame_source{FrameSource::PROBE};

inline FrameSource selected_frame_source() noexcept { return g_frame_source.load(std::memory_order_relaxed); }
inline void select_frame_source(FrameSource source) noexcept { g_frame_source.store(source, std::memory_order_relaxed); }

// As reports name it. Whether pipelines could be seen is recorded in the report itself.
inline const char* frame_source_name(bool sees_pipelines) noexcept {
    if (sees_pipelines) return "probe";
    return selected_frame_source() == FrameSource::KERNEL ? "kernel" : "mangohud_log";
}

} // namespace stuttometer::linux_port
