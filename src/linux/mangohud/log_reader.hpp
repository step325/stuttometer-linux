#pragma once

// Follows the MangoHud log of one process and turns its rows into present events.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include <linux/types.h>

#include "linux/capture/unique_fd.hpp"
#include "linux/mangohud/frame_clock.hpp"
#include "linux/mangohud/log_parser.hpp"
#include "stt_abi.h"
#include "stuttometer/privilege_utils.hpp"

namespace stuttometer::linux_port {

enum class LogState : uint8_t {
    NO_LOG,
    CALIBRATING,
    READING,
    NOT_PER_FRAME,  // rows at intervals (log_interval), not one for each frame
    INVALID,        // no header of a MangoHud log
};

class MangoHudLogReader {
public:
    using Emit = void (*)(void* context, const stt_event& event) noexcept;

    using Clock = uint64_t (*)();  // CLOCK_MONOTONIC in ns; tests bring their own

    explicit MangoHudLogReader(Clock now = &get_current_qpc) noexcept : now_(now) {}
    ~MangoHudLogReader();
    MangoHudLogReader(const MangoHudLogReader&) = delete;
    MangoHudLogReader& operator=(const MangoHudLogReader&) = delete;

    // Any thread: the reader changes to this file at its next poll. An empty file means none.
    void follow(uint32_t pid, UniqueFd file) noexcept;
    LogState state() const noexcept { return state_.load(std::memory_order_acquire); }
    // For other threads: not the state of the file before the last follow().
    LogState settled_state() const noexcept {
        return pending_.load(std::memory_order_acquire) == 0 ? state() : LogState::NO_LOG;
    }

    // Consumer thread only: emits a present for every complete row that was appended. Bounded
    // work, no allocation, no lock.
    void poll(Emit emit, void* context) noexcept;

private:
    static constexpr size_t BUFFER_BYTES = 64 * 1024;
    static constexpr int MAX_READS = 4;

    void adopt() noexcept;
    void skip_backlog() noexcept;
    void split_lines(uint64_t read_ns, Emit emit, void* context) noexcept;
    void on_line(std::string_view line, uint64_t read_ns, Emit emit, void* context) noexcept;
    bool check_cadence(const MangoHudRow& row) noexcept;
    void set_state(LogState state) noexcept { state_.store(state, std::memory_order_release); }

    const Clock now_;
    // pid in the high half, descriptor + 2 in the low half: 0 nothing new, 1 no file.
    std::atomic<uint64_t> pending_{0};
    std::atomic<LogState> state_{LogState::NO_LOG};

    UniqueFd file_;
    uint32_t pid_{0};
    uint64_t offset_{0};
    size_t used_{0};
    bool is_live_{false};         // past what was in the file when it was opened
    bool drops_line_{false};      // until the next newline
    uint64_t last_elapsed_ns_{0};
    uint32_t odd_rows_{0};
    uint32_t checked_rows_{0};
    MangoHudParser parser_;
    FrameClock clock_;
    std::array<char, BUFFER_BYTES> buffer_{};
};

} // namespace stuttometer::linux_port
