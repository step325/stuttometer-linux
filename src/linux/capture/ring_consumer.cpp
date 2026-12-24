#include "linux/capture/ring_consumer.hpp"

#include <cerrno>
#include <cstddef>
#include <system_error>

#include <bpf/libbpf.h>

#include "stuttometer/privilege_utils.hpp"

namespace stuttometer::linux_port {

namespace {

constexpr int DRAIN_INTERVAL_MS = 5;
// A program takes its timestamp shortly before it reserves the slot.
constexpr uint64_t WATERMARK_MARGIN_NS = 1'000'000;

static_assert(sizeof(stt_event) == 72, "kernel and user side must agree on the event layout");
static_assert(offsetof(stt_event, pid) == 32 && offsetof(stt_event, kind) == 52 && offsetof(stt_event, name) == 56);

} // namespace

int RingConsumer::start(int ring_fd, int second_ring_fd, const Handler& handler) {
    if (!wake_) return EMFILE;
    handler_ = handler;
    ring_ = ring_buffer__new(ring_fd, dispatch, this, nullptr);
    if (ring_ == nullptr) return errno != 0 ? errno : EINVAL;
    if (second_ring_fd >= 0 && ring_buffer__add(ring_, second_ring_fd, dispatch, this) != 0) {
        const int error = errno != 0 ? errno : EINVAL;
        ring_buffer__free(ring_);
        ring_ = nullptr;
        return error;
    }
    stop_requested_.store(false, std::memory_order_release);
    failed_.store(false, std::memory_order_release);
    try {
        thread_ = std::thread([this] { run(); });
    } catch (const std::system_error& error) {
        ring_buffer__free(ring_);
        ring_ = nullptr;
        return error.code().value();
    }
    return 0;
}

void RingConsumer::stop() noexcept {
    if (!thread_.joinable()) return;
    stop_requested_.store(true, std::memory_order_release);
    wake_.signal();
    thread_.join();
    ring_buffer__free(ring_);
    ring_ = nullptr;
}

void dispatch_event(const RingConsumer::Handler& handler, const void* data, size_t size) noexcept {
    if (size == sizeof(stt_event)) handler.on_event(handler.context, *static_cast<const stt_event*>(data));
}

int RingConsumer::dispatch(void* self, void* data, size_t size) noexcept {
    dispatch_event(static_cast<RingConsumer*>(self)->handler_, data, size);
    return 0;
}

bool RingConsumer::drain() noexcept {
    const uint64_t begun_ns = get_current_qpc();
    if (ring_buffer__consume(ring_) < 0) return false;
    const uint64_t watermark = begun_ns - WATERMARK_MARGIN_NS;
    handler_.on_drained(handler_.context, watermark);
    watermark_ns_.store(watermark, std::memory_order_release);
    return true;
}

void RingConsumer::run() noexcept {
    while (!stop_requested_.load(std::memory_order_acquire)) {
        if (!drain()) {
            failed_.store(true, std::memory_order_release);
            return;
        }
        wake_.wait(DRAIN_INTERVAL_MS);
    }
    drain();
}

} // namespace stuttometer::linux_port
