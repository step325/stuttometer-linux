#pragma once

// Linux additions to --redact (docs/linux-port/DESIGN.md, section 5).

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace stuttometer::linux_impl {

// Names the system gives away in every report. They are not personal, so a host name
// that is part of them is kept.
struct SystemNames {
    std::string kernel_release;       // uname -r
    std::vector<std::string> os_ids;  // ID and ID_LIKE of os-release
};

// ID and ID_LIKE values, in file order, from the content of an os-release file.
std::vector<std::string> parse_os_ids(std::string_view os_release);

// Rewrites text so that the upstream scanner also redacts what is Linux specific:
// - POSIX paths outside a closed list of system roots get a "C:" prefix, so the upstream
//   drive-path rule consumes them with its own quoting and delimiter rules;
// - user names under 4 characters are replaced when they are a path component;
// - the host name is replaced, unless it is one of the system names.
// Linear in the size of text.
std::string mark_sensitive_text(std::string_view text, std::string_view username, std::string_view hostname,
                                const SystemNames& system = {});

// Entry point used by redaction_utils.hpp: looks up the host and system names and clears
// username when it is "root" (not personal, and a common word in diagnoses).
std::string prepare_redaction(std::string_view text, std::string_view& username);

// Implementation detail of mark_sensitive_text. PathScanner is in redaction_paths_linux.cpp.
namespace redaction_detail {

inline constexpr size_t SHORT_NAME_LIMIT = 4;  // upstream replaces names of this length anywhere

inline bool is_alnum(char c) noexcept { return std::isalnum(static_cast<unsigned char>(c)) != 0; }
inline bool is_separator(char c) noexcept { return c == '/' || c == '\\'; }
inline bool contains(std::string_view set, char c) noexcept { return set.find(c) != std::string_view::npos; }
inline bool equals_ci(std::string_view a, std::string_view b) noexcept {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

inline constexpr std::string_view SEPARATORS = "/\\";
inline constexpr std::string_view NAME_END = " \n\r\t\"'`,;]}><):|";

// The user name as a whole path component starting at pos.
bool is_user_at(std::string_view text, size_t pos, std::string_view user) noexcept;

// True when root ("usr/lib") is made of the whole components found at pos.
bool is_root_at(std::string_view text, size_t pos, std::string_view root) noexcept;
bool is_system_root_at(std::string_view text, size_t pos) noexcept;

// Position of the first component in (start, end) that gives the user or a game library
// away, or npos.
size_t find_marker(std::string_view text, size_t start, size_t end, std::string_view user) noexcept;

// True when the system path in [start, end) says something personal anyway.
bool is_personal_system_path(std::string_view text, size_t start, size_t end, std::string_view user) noexcept;

struct PathMatch {
    std::string_view prefix;  // to insert, so that the upstream scanner redacts what follows
    size_t consumed{0};       // or: bytes to replace here with [PATH_REDACTED]
};

// Finds the paths to redact. Positions must be visited in increasing order.
class PathScanner {
public:
    PathScanner(std::string_view text, std::string_view user) : text_(text), user_(user) {}
    PathMatch at(size_t i) noexcept;

private:
    bool leads_to_marker(size_t i) noexcept;
    size_t bounded_length(size_t i, size_t end) const noexcept;

    std::string_view text_;
    std::string_view user_;
    size_t clean_until_{0};
    size_t marker_at_{0};
    size_t path_end_{0};
    size_t url_end_{0};
};

} // namespace redaction_detail

} // namespace stuttometer::linux_impl
