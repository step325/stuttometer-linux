// The three tier name ranking, and the search for a process of this user with it.
#include "linux/platform_internal.hpp"

#include <algorithm>
#include <cctype>
#include <tuple>

#include <unistd.h>

namespace stuttometer::linux_impl {

namespace {

char ascii_lower(char ch) noexcept {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
}

bool contains_ci(std::string_view haystack, std::string_view needle) noexcept {
    return std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                       [](char a, char b) { return ascii_lower(a) == ascii_lower(b); }) != haystack.end();
}

size_t code_points(std::string_view utf8) noexcept {
    return static_cast<size_t>(std::count_if(utf8.begin(), utf8.end(),
        [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

} // namespace

ProcessRanker::ProcessRanker(std::string_view target, bool exact_only, uint32_t preferred_pid) noexcept
    : target_(target), exact_only_(exact_only),
      has_exe_(target.size() >= 4 && equals_case_insensitive(target.substr(target.size() - 4), ".exe")),
      preferred_pid_(preferred_pid) {}

void ProcessRanker::consider(uint32_t pid, std::string_view name) noexcept {
    MatchTier tier = MatchTier::NONE;
    if (matches_process_name(name, target_)) {
        tier = MatchTier::EXACT;
    } else if (exact_only_ || target_.empty()) {
        return;
    } else if (!has_exe_ && equals_case_insensitive(name.substr(0, target_.size()), target_)) {
        tier = MatchTier::PREFIX;
    } else if (contains_ci(name, target_)) {
        tier = MatchTier::SUBSTRING;
    } else {
        return;
    }
    // Among exact matches the length does not count, and the preferred process always wins.
    const bool exact = tier == MatchTier::EXACT;
    const auto rank = [this](MatchTier t, size_t length, uint32_t id) {
        const bool preferred = t == MatchTier::EXACT && preferred_pid_ != 0 && id == preferred_pid_;
        return std::tuple(t, !preferred, length, id);
    };
    const size_t length = exact ? 0 : code_points(name);
    if (best_.tier != MatchTier::NONE && rank(best_.tier, best_length_, best_.pid) <= rank(tier, length, pid)) return;
    best_ = {pid, tier};
    best_length_ = length;
}

ProcessMatch select_process(const std::vector<ProcEntry>& processes, std::string_view target,
                            bool exact_only, uint32_t preferred_pid) {
    ProcessRanker ranker(target, exact_only, preferred_pid);
    for (const ProcEntry& entry : processes) ranker.consider(entry.pid, entry.name);
    return ranker.best();
}

std::optional<ProcessMatch> find_own_process(std::string_view target, bool exact_only, uint32_t preferred_pid) noexcept {
    ProcessRanker ranker(target, exact_only, preferred_pid);
    const auto consider = [](uint32_t pid, std::string_view argv0, std::string_view comm, void* context) {
        // The same form as in the printed name.
        const CleanName name(select_process_name(comm, argv0));
        auto& best = *static_cast<ProcessRanker*>(context);
        ProcessRanker next = best;
        next.consider(pid, name.view());
        if (next.best().pid != best.best().pid && is_owned_by(pid, getuid())) best = next;
    };
    // A failed scan is no answer: the caller must not take it for the end of the game.
    if (!visit_processes("/proc", consider, &ranker)) return std::nullopt;
    return ranker.best();
}

} // namespace stuttometer::linux_impl
