#include "linux/terminal_filter.hpp"

#include <algorithm>
#include <atomic>

#include "stuttometer/internal/redaction_utils.hpp"

namespace stuttometer::linux_port {

namespace {

std::atomic<bool> g_redact_errors{false};

bool is_control(unsigned char c) noexcept {
    return (c < 0x20 && c != '\n' && c != '\t') || c == 0x7F;
}

} // namespace

std::string without_control_characters(std::string_view text) {
    std::string clean;
    clean.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        const auto next = i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : 0;
        if (c == 0xC2 && next >= 0x80 && next <= 0x9F) {  // U+0080 to U+009F, one-character escapes
            clean += '?';
            ++i;
        } else {
            clean += is_control(c) ? '?' : text[i];
        }
    }
    return clean;
}

void redact_error_messages(bool enabled) noexcept {
    g_redact_errors.store(enabled, std::memory_order_relaxed);
}

bool has_redact_option(int argc, const char* const* argv) noexcept {
    // Also -r alone or among other short options. A value that looks like one hides more than asked, never less.
    return std::any_of(argv, argv + argc, [](std::string_view option) {
        if (option.starts_with("--")) return option == "--redact" || option.starts_with("--redact=");
        return option.starts_with('-') && option.find('r') != std::string_view::npos;
    });
}

TerminalFilter::~TerminalFilter() {
    if (!line_.empty()) write_redacted("\n");
    stream_.rdbuf(target_);
}

int TerminalFilter::overflow(int c) {
    if (c == traits_type::eof()) return traits_type::not_eof(c);
    const char text = static_cast<char>(c);
    return xsputn(&text, 1) == 1 ? c : traits_type::eof();
}

std::streamsize TerminalFilter::xsputn(const char* text, std::streamsize size) {
    const std::string clean = without_control_characters({text, static_cast<size_t>(size)});
    if (content_ == TerminalContent::ERRORS && g_redact_errors.load(std::memory_order_relaxed)) {
        write_redacted(clean);
        return size;
    }
    const auto length = static_cast<std::streamsize>(clean.size());
    return target_->sputn(clean.data(), length) == length ? size : 0;
}

void TerminalFilter::write_redacted(std::string_view text) {
    const std::lock_guard<std::mutex> lock(mutex_);
    line_ += text;
    const size_t end = line_.rfind('\n');
    if (end == std::string::npos) return;
    const std::string lines = redact_paths_and_usernames_in_text(std::string_view(line_).substr(0, end + 1));
    line_.erase(0, end + 1);
    target_->sputn(lines.data(), static_cast<std::streamsize>(lines.size()));
    target_->pubsync();
}

} // namespace stuttometer::linux_port
