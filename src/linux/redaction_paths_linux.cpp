// Finds where POSIX paths start and end. All of them are redacted, except those below the
// closed list of system roots in redaction_linux.cpp.
#include "stuttometer/linux/redaction_linux.hpp"

#include <algorithm>
#include <cctype>

namespace stuttometer::linux_impl::redaction_detail {

namespace {

constexpr auto NPOS = std::string_view::npos;

// Redacted even with one component, inside a URL or glued to punctuation ("-/home/x").
constexpr std::string_view PERSONAL_ROOTS[] = {
    "home", "root", "run", "mnt", "media", "tmp", "var", "opt", "usr", "data", "srv"};
constexpr std::string_view WEB_SCHEMES[] = {"http", "https", "steam"};

// README delimiters, without the apostrophe: scanning further only redacts more.
constexpr std::string_view PATH_END = "\n\r\t\"`,;]}><";

constexpr size_t MAX_ACCOUNT_LENGTH = 32;

bool is_alpha(char c) noexcept { return std::isalpha(static_cast<unsigned char>(c)) != 0; }

// True when a path component can start at pos.
bool is_name_at(std::string_view text, size_t pos) noexcept {
    return pos < text.size() && (!contains(NAME_END, text[pos]) || text[pos] == ':' || text[pos] == '|');
}

// "D:/data" is a Windows path: the upstream rule already covers it.
bool is_drive_colon(std::string_view text, size_t slash) noexcept {
    return slash >= 2 && text[slash - 1] == ':' && is_alpha(text[slash - 2]) &&
           (slash == 2 || !is_alnum(text[slash - 3]));
}

// True when pos continues a word ("50%/60%", "+/-") or a path, so that nothing
// absolute starts there. Dots and JSON escapes ("\/") before pos are looked through.
bool continues_word(std::string_view text, size_t pos) noexcept {
    while (pos > 0 && text[pos - 1] == '\\') --pos;
    while (pos > 0 && text[pos - 1] == '.') --pos;
    if (pos == 0) return false;
    const char prev = text[--pos];
    if (prev == '\\') return pos > 0 && contains("./\\", text[pos - 1]);  // inside "..\..\x"
    if (static_cast<unsigned char>(prev) < 0x80) return is_alnum(prev) || contains("/~-_+%", prev);
    const auto byte = [&](size_t at) { return static_cast<unsigned char>(text[at]); };
    for (int n = 0; n < 3 && pos > 0 && (byte(pos) & 0xC0) == 0x80; ++n) --pos;
    // Lead bytes of letters. C2, E2, E3 and EF start symbols: quotes, arrows, ellipsis.
    const unsigned char lead = byte(pos);
    return (lead >= 0xC3 && lead <= 0xE1) || (lead >= 0xE4 && lead <= 0xED);
}

bool is_web_url(std::string_view text, size_t slash) noexcept {
    const size_t colon_end = slash > 0 && text[slash - 1] == '\\' ? slash - 1 : slash;
    const size_t next = slash + 1 < text.size() && text[slash + 1] == '\\' ? slash + 2 : slash + 1;
    if (colon_end == 0 || text[colon_end - 1] != ':' || next >= text.size() || text[next] != '/') return false;
    if (next + 1 < text.size() && text[next + 1] == '/') return false;
    return std::any_of(std::begin(WEB_SCHEMES), std::end(WEB_SCHEMES), [&](std::string_view scheme) {
        if (colon_end < scheme.size() + 1) return false;
        const size_t start = colon_end - 1 - scheme.size();
        return equals_ci(text.substr(start, scheme.size()), scheme) && (start == 0 || !is_alnum(text[start - 1]));
    });
}

// True when the component at first is followed by another one. It may contain spaces
// and brackets ("/My Games (old)/x"), not a spaced slash ("/a / b").
bool has_second_component(std::string_view text, size_t first) noexcept {
    bool open = false;
    for (size_t at = first; at < text.size(); ++at) {
        const char c = text[at];
        if (is_separator(c)) {
            if (at == first || text[at - 1] == ' ') return false;
            const size_t next = text.find_first_not_of(SEPARATORS, at);
            return is_name_at(text, next) || (next != NPOS && text[next] == ' ' && text[next - 1] == '\\');
        }
        if (c == ' ' && at < first + 2) return false;  // "9 /s on DPC/ISR"
        if (c == '\'' && (at + 1 == text.size() || !is_alnum(text[at + 1]))) return false;
        if (contains("([{", c)) open = true;
        else if (contains(")]}", c) ? !open : contains(PATH_END, c)) return false;
    }
    return false;
}

// "~/x" and "~name/x".
bool is_home_at(std::string_view text, size_t pos) noexcept {
    size_t end = pos + 1;
    if (end < text.size() && (is_alpha(text[end]) || text[end] == '_')) {
        if (continues_word(text, pos)) return false;
        const size_t limit = std::min(text.size(), end + MAX_ACCOUNT_LENGTH);
        while (end < limit && (is_alnum(text[end]) || contains("_-.", text[end]))) ++end;
    } else if (pos > 0 && (is_alnum(text[pos - 1]) || contains("/~", text[pos - 1]))) {
        return false;
    }
    if (end < text.size() && text[end] == '\\') ++end;
    return end < text.size() && text[end] == '/';
}

// "./x" and "../x", with either separator.
bool is_relative_at(std::string_view text, size_t pos) noexcept {
    if (pos > 0 && text[pos - 1] == '.') return false;
    const size_t end = text.substr(pos, 2) == ".." ? pos + 2 : pos + 1;
    if (end >= text.size() || !is_separator(text[end]) || continues_word(text, pos)) return false;
    return is_name_at(text, text.find_first_not_of(SEPARATORS, end));
}

enum class Start {
    None,
    Candidate,  // a path only if it leads to the user or to a game library
    System,
    Unknown,    // redacted, except inside a web URL
    Personal
};

Start slash_start(std::string_view text, size_t pos) noexcept {
    const char prev = pos == 0 ? ' ' : text[pos - 1];
    if (is_alnum(prev) || prev == '/' || prev == '~' || is_drive_colon(text, pos)) return Start::None;
    const size_t first = text.find_first_not_of('/', pos);
    if (first == NPOS) return Start::None;
    if (is_web_url(text, pos)) return Start::Candidate;
    if (is_system_root_at(text, first)) return Start::System;
    for (const std::string_view root : PERSONAL_ROOTS) {
        if (is_root_at(text, first, root)) return Start::Personal;
    }
    // Upstream keeps "///x/y" (test_json_schema); after a colon it is "file:///x/y".
    if (continues_word(text, pos) || (first - pos > 2 && prev != ':')) return Start::Candidate;
    // ".../x" is a shortened path: one component is enough.
    const bool is_path = prev == '.' ? is_name_at(text, first) : has_second_component(text, first);
    return is_path ? Start::Unknown : Start::Candidate;
}

Start start_at(std::string_view text, size_t pos) noexcept {
    switch (text[pos]) {
        case '/': return slash_start(text, pos);
        case '~': return is_home_at(text, pos) ? Start::Personal : Start::None;
        case '.': return is_relative_at(text, pos) ? Start::Unknown : Start::None;
        default: return Start::None;
    }
}

// Position of the next path or hard delimiter after pos. These segments do not overlap,
// so scanning one per path is linear.
size_t segment_end(std::string_view text, size_t pos) noexcept {
    pos = std::min(text.find_first_not_of("./\\", pos + 1), text.size());
    for (; pos < text.size() && !contains(PATH_END, text[pos]); ++pos) {
        if (start_at(text, pos) > Start::Candidate) break;
    }
    return pos;
}

} // namespace

PathMatch PathScanner::at(size_t i) noexcept {
    Start start = start_at(text_, i);
    if (start == Start::None) return {};
    if (i >= url_end_ && text_[i] == '/' && is_web_url(text_, i)) {
        url_end_ = std::min(text_.find_first_of(" \n\r\t\"'`<>,;|)]}", i), text_.size());
    }
    const bool in_url = i < url_end_;
    if (in_url && start == Start::Unknown) start = Start::Candidate;
    if (start == Start::Candidate && !leads_to_marker(i)) return {};
    const size_t end = in_url || start == Start::Candidate ? i : segment_end(text_, i);
    if (start == Start::System && !is_personal_system_path(text_, i, std::max(end, i + 1), user_)) return {};
    if (const size_t length = bounded_length(i, end); length > 0) return {{}, length};
    return {text_[i] == '/' ? "C:" : "C:/", 0};
}

// Length of the path at i when it certainly ends before end: unquoted, no brackets, and
// followed by another absolute path, which is then classified on its own. Any other space
// may belong to a file name, so 0 leaves the end to the upstream rules.
size_t PathScanner::bounded_length(size_t i, size_t end) const noexcept {
    if (end <= i + 2 || end >= text_.size() || contains(PATH_END, text_[end])) return 0;
    if (!contains(" :", text_[end - 1]) || text_[end - 2] == '\\') return 0;
    if (i > 0 && contains("\"'`", text_[i - 1])) return 0;
    std::string_view path = text_.substr(i, end - i);
    if (path.find_first_of("'()[{") != NPOS) return 0;
    while (path.size() > 1 && contains(" .:!?", path.back())) path.remove_suffix(1);
    return path.size();
}

// The answer and the path end are cached, so that each byte is scanned a bounded number
// of times: a candidate before a known marker leads to it, and a suffix of a path
// without markers has none either.
bool PathScanner::leads_to_marker(size_t i) noexcept {
    if (i < marker_at_) return true;
    if (i < clean_until_) return false;
    if (i >= path_end_) path_end_ = std::min(text_.find_first_of(PATH_END, i), text_.size());
    const size_t found = find_marker(text_, i, path_end_, user_);
    if (found == NPOS) {
        clean_until_ = path_end_;
        return false;
    }
    marker_at_ = found;
    return true;
}

} // namespace stuttometer::linux_impl::redaction_detail
