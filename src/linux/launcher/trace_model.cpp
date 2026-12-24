#include "linux/launcher/trace_model.hpp"

#include <algorithm>

#include "linux/launcher/strings.hpp"

namespace stuttometer::launcher {

namespace {

constexpr qint64 MIN_SPAN_MS = 60'000;
constexpr double MIN_TOP_MS = 50;  // three frames at 60 FPS: less than this must look small
constexpr double TOP_PER_USUAL = 2;  // the usual stutter reaches half the height
constexpr qint64 SECOND = 1000, MINUTE = 60 * SECOND, HOUR = 60 * MINUTE;
constexpr qint64 TICK_STEPS[] = {10 * SECOND, 30 * SECOND, MINUTE,   2 * MINUTE, 5 * MINUTE, 10 * MINUTE, 15 * MINUTE,
                                 30 * MINUTE, HOUR,        2 * HOUR, 6 * HOUR,   12 * HOUR,  24 * HOUR};

void merge_into(Lane& all, const Lane& lane) {
    all.count += lane.count;
    all.longest_ms = std::max(all.longest_ms, lane.longest_ms);
    all.spikes.insert(all.spikes.end(), lane.spikes.begin(), lane.spikes.end());
}

} // namespace

void TraceModel::begin(qint64 now_ms) {
    *this = {};
    start_ms_ = now_ms_ = now_ms;
}

void TraceModel::advance(qint64 now_ms) { now_ms_ = std::max(now_ms_, now_ms); }

int TraceModel::add(const ReportEntry& entry) {
    const QString cause = cause_label(entry.cause);
    auto lane = std::find_if(lanes_.begin(), lanes_.end(), [&](const Lane& item) { return item.cause == cause; });
    if (lane == lanes_.end()) lane = lanes_.insert(lanes_.end(), Lane{.cause = cause, .count = 0, .longest_ms = 0, .spikes = {}});
    ++total_;
    ++lane->count;
    lane->longest_ms = std::max(lane->longest_ms, entry.duration_ms);
    if (entry.duration_ms > 0) {
        durations_.insert(std::upper_bound(durations_.begin(), durations_.end(), entry.duration_ms), entry.duration_ms);
    }
    if (entry.time.isValid()) {
        const qint64 at_ms = entry.time.toMSecsSinceEpoch();
        lane->spikes.push_back({total_, at_ms, entry.duration_ms});
        start_ms_ = std::min(start_ms_, at_ms);
        advance(at_ms);
    }
    return total_;
}

std::vector<Lane> TraceModel::lanes(size_t limit) const {
    std::vector<Lane> sorted = lanes_;
    std::stable_sort(sorted.begin(), sorted.end(), [](const Lane& a, const Lane& b) { return a.count > b.count; });
    if (limit == 0 || sorted.size() <= limit) return sorted;
    Lane rest{.cause = say(text::CAUSE_OTHERS), .count = 0, .longest_ms = 0, .spikes = {}};
    for (size_t i = limit - 1; i < sorted.size(); ++i) merge_into(rest, sorted[i]);
    sorted.resize(limit - 1);
    sorted.push_back(std::move(rest));
    return sorted;
}

qint64 TraceModel::end_ms() const noexcept { return std::max(now_ms_, start_ms_ + MIN_SPAN_MS); }

double TraceModel::position(qint64 at_ms) const {
    return static_cast<double>(at_ms - start_ms_) / static_cast<double>(end_ms() - start_ms_);
}

double TraceModel::height(double duration_ms) const { return std::clamp(duration_ms / top_ms(), 0.0, 1.0); }

double TraceModel::top_ms() const {
    if (durations_.empty()) return MIN_TOP_MS;
    const double usual = durations_[durations_.size() / 2];
    return std::max(MIN_TOP_MS, std::min(durations_.back(), TOP_PER_USUAL * usual));
}

std::vector<qint64> TraceModel::ticks(int most, int utc_offset_s) const {
    const qint64 offset = utc_offset_s * SECOND;
    for (const qint64 step : TICK_STEPS) {
        const qint64 first = ((start_ms_ + offset) / step + 1) * step - offset;
        if (first > end_ms()) return {};
        if ((end_ms() - first) / step + 1 > most) continue;
        std::vector<qint64> times;
        for (qint64 at = first; at <= end_ms(); at += step) times.push_back(at);
        return times;
    }
    return {};
}

} // namespace stuttometer::launcher
