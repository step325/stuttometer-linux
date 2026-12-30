#pragma once

// Turns system-ring events (scheduler, interrupts, disk, memory) into records.
// Runs on the system consumer thread only.

#include <array>
#include <cstdint>

#include "linux/capture/event_sink.hpp"

namespace stuttometer::linux_port {

class SystemTranslator {
public:
    explicit SystemTranslator(const EventSink& sink) noexcept : sink_(sink) {}

    void on_event(const stt_event& event) noexcept;

    // Emits the episodes that ended before now_ns. Called after every drain.
    void flush_episodes(uint64_t now_ns) noexcept;

    // Emits every open episode as it stood at until_ns: a snapshot up to there must not miss a cause that goes on.
    void close_episodes(uint64_t until_ns) noexcept;

private:
    // Consecutive events of one thread that only matter together.
    struct Episode {
        stt_event last{};
        uint64_t start_ns{0};
        uint64_t total_ns{0};
        uint64_t total_bytes{0};
        bool active{false};
    };
    using EpisodeTable = std::array<Episode, 64>;
    using Finish = void (SystemTranslator::*)(Episode&) noexcept;

    void on_softirq(const stt_event& event) noexcept;
    void on_hardirq(const stt_event& event) noexcept;
    void on_resume(const stt_event& event) noexcept;
    void on_block_io(const stt_event& event) noexcept;
    void on_major_fault(const stt_event& event) noexcept;
    void on_growth(const stt_event& event) noexcept;
    void on_physical_stall(const stt_event& event) noexcept;
    void extend(EpisodeTable& table, const stt_event& event, uint64_t gap_ns, Finish finish) noexcept;
    void flush(EpisodeTable& table, uint64_t now_ns, uint64_t gap_ns, Finish finish) noexcept;
    void close(EpisodeTable& table, uint64_t until_ns, Finish finish) noexcept;
    void finish_growth(Episode& episode) noexcept;
    void finish_faults(Episode& episode) noexcept;
    void finish_io_wait(Episode& episode) noexcept;
    void finish_preemption(Episode& episode) noexcept;

    EventSink sink_;
    EpisodeTable growths_{};      // chunks of 4 MiB from the kernel side
    EpisodeTable faults_{};       // major faults
    EpisodeTable io_waits_{};     // sleeps until storage answered
    EpisodeTable preemptions_{};  // waits for a CPU
};

} // namespace stuttometer::linux_port
