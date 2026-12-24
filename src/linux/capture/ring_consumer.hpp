#pragma once

// One thread that drains one or two BPF ring buffers.

#include <atomic>
#include <cstdint>
#include <thread>

#include <linux/types.h>

#include "linux/capture/wake_event.hpp"
#include "stt_abi.h"

struct ring_buffer;

namespace stuttometer::linux_port {

class RingConsumer {
public:
    // Both run on the consumer thread and must not block, allocate or throw.
    struct Handler {
        void (*on_event)(void* context, const stt_event& event) noexcept;
        void (*on_drained)(void* context, uint64_t watermark_ns) noexcept;
        void* context;
    };

    RingConsumer() = default;
    ~RingConsumer() { stop(); }
    RingConsumer(const RingConsumer&) = delete;
    RingConsumer& operator=(const RingConsumer&) = delete;

    // Returns 0 or an errno value. A second ring is read by the same thread; -1 for none.
    int start(int ring_fd, int second_ring_fd, const Handler& handler);
    void stop() noexcept;  // drains what is left, then joins
    void request_drain() const noexcept { wake_.signal(); }

    // Every event that completed before this time was handled.
    uint64_t watermark_ns() const noexcept { return watermark_ns_.load(std::memory_order_acquire); }
    bool is_running() const noexcept { return thread_.joinable(); }
    bool has_failed() const noexcept { return failed_.load(std::memory_order_acquire); }

private:
    static int dispatch(void* self, void* data, size_t size) noexcept;
    void run() noexcept;
    bool drain() noexcept;

    Handler handler_{};
    ring_buffer* ring_{nullptr};
    WakeEvent wake_;
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> failed_{false};
    std::atomic<uint64_t> watermark_ns_{0};
    std::thread thread_;
};

// Passes on a ring entry if it is exactly one event. The kernel side writes nothing else.
void dispatch_event(const RingConsumer::Handler& handler, const void* data, size_t size) noexcept;

} // namespace stuttometer::linux_port
