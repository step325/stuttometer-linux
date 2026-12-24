#pragma once

// The stutters of one capture as the pens of a chart recorder: one lane for each cause, all on the same
// clock and the same scale. No drawing here.

#include <vector>

#include <QString>

#include "linux/launcher/report_file.hpp"

namespace stuttometer::launcher {

struct Spike {
    int number{0};          // of the stutter in this capture, from 1
    qint64 at_ms{0};        // since 1970, UTC
    double duration_ms{0};  // 0 for sound dropouts
};

struct Lane {
    QString cause;  // as it is shown
    int count{0};   // also of the stutters that have no time and so no spike
    double longest_ms{0};
    std::vector<Spike> spikes;
};

class TraceModel {
public:
    void begin(qint64 now_ms);    // forgets everything
    void advance(qint64 now_ms);  // the paper moves on
    int add(const ReportEntry& entry);  // returns the number of the stutter

    int total() const noexcept { return total_; }
    // Most frequent cause first, the older one when equal. What does not fit is put together in a last lane.
    std::vector<Lane> lanes(size_t limit) const;

    qint64 start_ms() const noexcept { return start_ms_; }
    qint64 end_ms() const noexcept;         // at least a minute after the start
    double position(qint64 at_ms) const;    // 0 at the start, 1 at the end
    double height(double duration_ms) const;  // 0 to 1; 1 also for what is longer than top_ms()
    double top_ms() const;                  // one long freeze must not flatten all the others
    std::vector<qint64> ticks(int most, int utc_offset_s) const;  // round times of the clock on the wall

private:
    std::vector<Lane> lanes_;  // in the order of appearance
    std::vector<double> durations_;  // sorted
    qint64 start_ms_{0};
    qint64 now_ms_{0};
    int total_{0};
};

} // namespace stuttometer::launcher
