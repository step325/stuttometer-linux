// PID <-> name public API with the same TTL caches as the Windows implementation.
#include "linux/platform_internal.hpp"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <unordered_map>

namespace stuttometer {

namespace {

using Clock = std::chrono::steady_clock;

struct CachedName {
    std::string name;
    Clock::time_point cached_at;
};

struct CachedPid {
    linux_impl::ProcessMatch match;
    Clock::time_point cached_at;
};

// Drops stale entries, then the oldest quarter if the cache is still full.
template <typename Map>
void prune_cache(Map& cache, size_t capacity, Clock::time_point now, Clock::duration stale) {
    if (cache.size() < capacity) return;
    std::erase_if(cache, [&](const auto& item) { return now - item.second.cached_at > stale; });
    if (cache.size() < capacity) return;
    std::vector<std::pair<Clock::time_point, typename Map::key_type>> entries;
    entries.reserve(cache.size());
    for (const auto& [key, item] : cache) entries.emplace_back(item.cached_at, key);
    std::sort(entries.begin(), entries.end());
    for (size_t i = 0; i < capacity / 4 && i < entries.size(); ++i) cache.erase(entries[i].second);
}

// A cached positive result must still be alive and satisfy the tier it was found with.
bool still_matches(const linux_impl::ProcessMatch& match, const std::string& target) {
    if (!linux_impl::is_live_process(match.pid)) return false;
    const std::vector<linux_impl::ProcEntry> one{{match.pid, linux_impl::read_process_name(match.pid)}};
    return linux_impl::select_process(one, target, false, 0).tier == match.tier;
}

} // namespace

std::string get_process_name_by_pid(uint32_t pid) {
    static std::unordered_map<uint32_t, CachedName> cache;
    static std::mutex cache_mutex;

    const auto now = Clock::now();
    {
        std::lock_guard<std::mutex> lock(cache_mutex);
        const auto it = cache.find(pid);
        if (it != cache.end() &&
            now - it->second.cached_at < std::chrono::seconds(privilege_tuning::PROCESS_NAME_TTL_SEC)) {
            return it->second.name;
        }
    }

    std::string name = linux_impl::read_process_name(pid);
    if (name.empty()) name = "PID_" + std::to_string(pid);

    std::lock_guard<std::mutex> lock(cache_mutex);
    prune_cache(cache, privilege_tuning::PROCESS_NAME_CACHE_CAPACITY, now,
                std::chrono::seconds(privilege_tuning::PROCESS_NAME_STALE_SEC));
    cache[pid] = {name, now};
    return name;
}

uint32_t resolve_process_name_to_pid(const std::string& process_name) {
    const size_t sep = process_name.find_last_of("/\\:");
    std::string target = sep == std::string::npos ? process_name : process_name.substr(sep + 1);
    if (target.empty()) target = process_name;
    if (target.empty()) return 0;

    static std::unordered_map<std::string, CachedPid> cache;
    static std::mutex cache_mutex;

    const auto now = Clock::now();
    CachedPid cached{};
    bool has_cached = false;
    {
        std::lock_guard<std::mutex> lock(cache_mutex);
        const auto it = cache.find(target);
        if (it != cache.end()) {
            cached = it->second;
            has_cached = true;
        }
    }
    if (has_cached) {
        const auto age = now - cached.cached_at;
        if (cached.match.pid == 0) {
            if (age < std::chrono::milliseconds(privilege_tuning::PID_RESOLVE_NEGATIVE_TTL_MS)) return 0;
        } else if ((cached.match.tier == linux_impl::MatchTier::EXACT || age < std::chrono::seconds(1)) &&
                   still_matches(cached.match, target)) {
            return cached.match.pid;
        }
    }

    const auto found = linux_impl::find_own_process(target, false, 0);
    if (!found) return 0;

    std::lock_guard<std::mutex> lock(cache_mutex);
    prune_cache(cache, privilege_tuning::PID_RESOLVE_CACHE_CAPACITY, now,
                std::chrono::milliseconds(privilege_tuning::PID_RESOLVE_CACHE_STALE_MS));
    cache[target] = {*found, now};
    return found->pid;
}

} // namespace stuttometer
