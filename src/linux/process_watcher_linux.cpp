// Platform half of ProcessWatcher; the polling loop lives in src/process_watcher.cpp.
#include "stuttometer/internal/process_watcher.hpp"
#include "linux/platform_internal.hpp"

namespace stuttometer {

namespace {

constexpr size_t MAX_TARGET_CHARS = 270;

// The target always fits: prepare_target bounds it. wchar_t holds whole code points here.
size_t encode_utf8(std::wstring_view text, char (&out)[MAX_TARGET_CHARS * 4]) noexcept {
    size_t size = 0;
    for (const wchar_t wide : text.substr(0, MAX_TARGET_CHARS)) {
        const auto cp = static_cast<uint32_t>(wide);
        const int tail = cp < 0x80 ? 0 : cp < 0x800 ? 1 : cp < 0x10000 ? 2 : 3;
        constexpr uint8_t LEAD[] = {0x00, 0xC0, 0xE0, 0xF0};
        out[size++] = static_cast<char>(LEAD[tail] | (cp >> (6 * tail)));
        for (int i = tail - 1; i >= 0; --i) out[size++] = static_cast<char>(0x80 | ((cp >> (6 * i)) & 0x3F));
    }
    return size;
}

} // namespace

bool ProcessWatcher::prepare_target(std::string_view target_process) {
    target_wide_.clear();
    target_wide_exe_.clear();
    target_wide_lower_.clear();
    target_has_exe_ = false;
    if (target_process.empty() || target_process.size() > 32768) return false;

    const size_t slash = target_process.find_last_of("/\\:");
    std::string_view clean_name = slash != std::string_view::npos ? target_process.substr(slash + 1) : target_process;
    if (clean_name.empty()) clean_name = target_process;
    if (clean_name.size() + 4 > MAX_TARGET_CHARS) return false;

    // Matching is done on UTF-8 by select_process, so only target_wide_ is needed here.
    target_wide_ = utf8_to_utf16(clean_name);
    return true;
}

// Runs at every poll, so like the Windows version it makes no heap allocation.
std::optional<uint32_t> ProcessWatcher::try_find_target_pid_snapshot(uint32_t preferred_pid) const noexcept {
    char target[MAX_TARGET_CHARS * 4];
    const size_t length = encode_utf8(target_wide_, target);
    if (length == 0) return 0;
    const auto match = linux_impl::find_own_process(std::string_view(target, length), exact_match_only_, preferred_pid);
    if (!match) return std::nullopt;
    return match->pid;
}

} // namespace stuttometer
