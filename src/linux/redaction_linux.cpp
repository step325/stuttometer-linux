// What is personal on Linux (names, roots, markers) and the entry point of the redaction.
// The upstream scanner already knows how a path ends (quotes, delimiters, balanced
// brackets), so redaction_paths_linux.cpp mostly prefixes POSIX paths with "C:" and lets
// its drive-path rule consume them.
#include "stuttometer/linux/redaction_linux.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>

#include <sys/utsname.h>
#include <unistd.h>

namespace stuttometer::linux_impl {

using namespace redaction_detail;

namespace {

constexpr auto NPOS = std::string_view::npos;
constexpr size_t MACHINE_ID_LENGTH = 32;

// Roots whose file names help a diagnosis and are not personal.
struct SystemRoot {
    std::string_view path;
    std::string_view personal[4];  // components that make a path below this root personal
};
constexpr SystemRoot SYSTEM_ROOTS[] = {
    {"sys", {}}, {"proc", {"root", "cwd"}}, {"dev", {"shm", "mapper", "disk", "by-id"}},
    {"usr/lib", {}}, {"usr/lib32", {}}, {"usr/lib64", {}}, {"usr/libexec", {}}, {"usr/bin", {}}, {"usr/share", {}},
    {"lib", {}}, {"lib32", {}}, {"lib64", {}}, {"bin", {}}, {"boot", {}},
    {"etc", {"NetworkManager", "wireguard", "openvpn"}}};
// Components that make a path personal whatever its root is.
constexpr std::string_view LIBRARY_MARKERS[] = {"steamapps", "compatdata", "steamlibrary"};

const SystemRoot* find_system_root(std::string_view text, size_t first) noexcept {
    const auto* found = std::find_if(std::begin(SYSTEM_ROOTS), std::end(SYSTEM_ROOTS),
                                     [&](const SystemRoot& root) { return is_root_at(text, first, root.path); });
    return found == std::end(SYSTEM_ROOTS) ? nullptr : found;
}

bool is_marker_at(std::string_view text, size_t pos, std::string_view user) noexcept {
    return is_user_at(text, pos, user) ||
           std::any_of(std::begin(LIBRARY_MARKERS), std::end(LIBRARY_MARKERS), [&](std::string_view marker) {
               return equals_ci(text.substr(pos, marker.size()), marker);
           });
}

bool is_host_at(std::string_view text, size_t pos, std::string_view host) noexcept {
    if (!equals_ci(text.substr(pos, host.size()), host)) return false;
    const size_t end = pos + host.size();
    return (pos == 0 || !is_alnum(text[pos - 1])) && (end == text.size() || !is_alnum(text[end]));
}

// True when text[pos, pos + length) lies inside an occurrence of the kernel release.
bool is_inside_release(std::string_view text, size_t pos, size_t length, std::string_view release) noexcept {
    for (size_t offset = 0; offset + length <= release.size() && offset <= pos; ++offset) {
        if (text.substr(pos - offset, release.size()) == release) return true;
    }
    return false;
}

bool is_personal_host(std::string_view host, const SystemNames& system) noexcept {
    if (host.size() < SHORT_NAME_LIMIT || equals_ci(host, "localhost")) return false;
    return std::none_of(system.os_ids.begin(), system.os_ids.end(),
                        [host](const std::string& id) { return equals_ci(id, host); });
}

std::string read_host_name() {
    std::array<char, 256> buffer{};
    return gethostname(buffer.data(), buffer.size() - 1) == 0 ? std::string(buffer.data()) : std::string();
}

SystemNames read_system_names() {
    SystemNames names;
    utsname kernel{};
    if (uname(&kernel) == 0) names.kernel_release = kernel.release;
    std::ifstream file("/etc/os-release");
    if (!file) file.open("/usr/lib/os-release");
    if (file) names.os_ids = parse_os_ids(std::string(std::istreambuf_iterator<char>(file), {}));
    return names;
}

} // namespace

namespace redaction_detail {

// Short names are case sensitive, like Linux accounts, so that "DPC/ISR" survives a
// user called "isr".
bool is_user_at(std::string_view text, size_t pos, std::string_view user) noexcept {
    if (user.empty() || text.size() - pos < user.size()) return false;
    const std::string_view found = text.substr(pos, user.size());
    if (user.size() < SHORT_NAME_LIMIT ? found != user : !equals_ci(found, user)) return false;
    const auto in_name = [](char c) { return is_alnum(c) || c == '_' || c == '-' || c == '$'; };
    const size_t end = pos + user.size();
    if (end == text.size()) return true;
    if (text[end] != '.') return !in_name(text[end]);
    // "bob.txt" is another name, but upstream cuts "bob.G:/x" at the drive letter.
    const std::string_view after = text.substr(end + 1, 3);
    return after.empty() || !in_name(after[0]) || (after.size() == 3 && after[1] == ':' && is_separator(after[2]));
}

bool is_name_end(std::string_view text, size_t pos) noexcept {
    const auto stops = [&](size_t at) { return at >= text.size() || contains(NAME_END, text[at]); };
    return stops(pos) || is_separator(text[pos]) || (contains(".!?", text[pos]) && stops(pos + 1));
}

bool is_root_at(std::string_view text, size_t pos, std::string_view root) noexcept {
    while (true) {
        const size_t slash = root.find('/');
        const std::string_view name = root.substr(0, slash);
        if (text.substr(pos, name.size()) != name || !is_name_end(text, pos + name.size())) return false;
        if (slash == NPOS) return true;
        const size_t next = text.find_first_not_of(SEPARATORS, pos + name.size());
        if (next == NPOS || next == pos + name.size()) return false;
        root.remove_prefix(slash + 1);
        pos = next;
    }
}

bool is_system_root_at(std::string_view text, size_t pos) noexcept { return find_system_root(text, pos) != nullptr; }

size_t find_marker(std::string_view text, size_t start, size_t end, std::string_view user) noexcept {
    for (size_t i = start + 1; i < end; ++i) {
        if (is_separator(text[i - 1]) && is_marker_at(text, i, user)) return i;
    }
    return NPOS;
}

bool is_personal_system_path(std::string_view text, size_t start, size_t end, std::string_view user) noexcept {
    const SystemRoot* root = find_system_root(text, text.find_first_not_of('/', start));
    if (root == nullptr || find_marker(text, start, end, user) != NPOS) return true;
    for (size_t i = start + 1; i < end; ++i) {
        if (!is_separator(text[i - 1])) continue;
        if (is_root_at(text, i, "..")) return true;  // leaves the root
        const std::string_view id = text.substr(i, MACHINE_ID_LENGTH);
        if (id.size() == MACHINE_ID_LENGTH && id.find_first_not_of("0123456789abcdef") == NPOS) return true;
        const auto matches = [&](std::string_view name) { return !name.empty() && is_root_at(text, i, name); };
        if (std::any_of(std::begin(root->personal), std::end(root->personal), matches)) return true;
    }
    return false;
}

} // namespace redaction_detail

std::vector<std::string> parse_os_ids(std::string_view os_release) {
    constexpr std::string_view BLANK = " \t\r\"'";
    std::vector<std::string> ids;
    while (!os_release.empty()) {
        const size_t line_end = std::min(os_release.find('\n'), os_release.size());
        std::string_view line = os_release.substr(0, line_end);
        os_release.remove_prefix(std::min(line_end + 1, os_release.size()));
        if (line.starts_with("ID=")) line.remove_prefix(3);
        else if (line.starts_with("ID_LIKE=")) line.remove_prefix(8);
        else continue;
        for (size_t at = line.find_first_not_of(BLANK); at != NPOS;) {
            const size_t end = std::min(line.find_first_of(BLANK, at), line.size());
            ids.emplace_back(line.substr(at, end - at));
            at = line.find_first_not_of(BLANK, end);
        }
    }
    return ids;
}

std::string mark_sensitive_text(std::string_view text, std::string_view username, std::string_view hostname,
                                const SystemNames& system) {
    const std::string_view short_user = username.size() < SHORT_NAME_LIMIT ? username : std::string_view{};
    const bool personal_host = is_personal_host(hostname, system);
    PathScanner paths(text, username);
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        const PathMatch path = paths.at(i);
        if (path.consumed > 0) {
            out.append("[PATH_REDACTED]");
            i += path.consumed;
            continue;
        }
        out.append(path.prefix);
        if (i > 0 && (is_separator(text[i - 1]) || text[i - 1] == '~') && is_user_at(text, i, short_user)) {
            out.append("REDACTED");
            i += short_user.size();
        } else if (personal_host && is_host_at(text, i, hostname) &&
                   !is_inside_release(text, i, hostname.size(), system.kernel_release)) {
            out.append("REDACTED");
            i += hostname.size();
        } else {
            out.push_back(text[i++]);
        }
    }
    return out;
}

std::string prepare_redaction(std::string_view text, std::string_view& username) {
    static const std::string host = read_host_name();
    static const SystemNames system = read_system_names();
    if (username == "root") username = {};
    return mark_sensitive_text(text, username, host, system);
}

} // namespace stuttometer::linux_impl
