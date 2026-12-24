#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include <linux/types.h>

#include "stt_abi.h"

namespace stuttometer::linux_port {

struct FunctionAddress {
    uint32_t pid{0};
    stt_api api{STT_API_NONE};
    uint64_t address{0};
};

// One producer (frames consumer), one reader (supervisor). A full queue drops the item:
// games ask for each function a few times, not thousands.
class AddressQueue {
public:
    bool push(const FunctionAddress& item) noexcept {
        const size_t tail = tail_.load(std::memory_order_relaxed);
        if (tail - head_.load(std::memory_order_acquire) == items_.size()) return false;
        items_[tail % items_.size()] = item;
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    bool pop(FunctionAddress& item) noexcept {
        const size_t head = head_.load(std::memory_order_relaxed);
        if (head == tail_.load(std::memory_order_acquire)) return false;
        item = items_[head % items_.size()];
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

private:
    std::array<FunctionAddress, 256> items_{};
    std::atomic<size_t> head_{0};
    std::atomic<size_t> tail_{0};
};

} // namespace stuttometer::linux_port
