#pragma once

#include <cerrno>
#include <cstdint>

#include <poll.h>
#include <sys/eventfd.h>

#include "linux/capture/unique_fd.hpp"

namespace stuttometer::linux_port {

// Lets any thread, or a noexcept hot path, wake a sleeping thread.
class WakeEvent {
public:
    WakeEvent() : fd_(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {}

    explicit operator bool() const noexcept { return static_cast<bool>(fd_); }
    int fd() const noexcept { return fd_.get(); }

    void signal() const noexcept {
        const uint64_t one = 1;
        [[maybe_unused]] const ssize_t written = write(fd_.get(), &one, sizeof(one));
    }

    // Returns after a signal or the timeout, whichever comes first.
    void wait(int timeout_ms) const noexcept {
        pollfd item{fd_.get(), POLLIN, 0};
        poll(&item, 1, timeout_ms);
        uint64_t count = 0;
        [[maybe_unused]] const ssize_t consumed = read(fd_.get(), &count, sizeof(count));
    }

private:
    UniqueFd fd_;
};

} // namespace stuttometer::linux_port
