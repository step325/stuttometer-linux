// Pure decisions of the privilege drop, plus the environment reset.
#include "linux/privileges.hpp"
#include "linux/anticheat/check_command.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <sstream>
#include <vector>

#include <pwd.h>
#include <unistd.h>

namespace stuttometer::linux_port {

namespace {

std::optional<InvokingUser> read_account(const passwd* entry, std::string_view wanted, std::string& error) {
    if (entry == nullptr) {
        error = "user '" + std::string(wanted) + "' does not exist";
        return std::nullopt;
    }
    if (entry->pw_uid == 0) {
        error = "the capture must continue as a normal user, not root";
        return std::nullopt;
    }
    return InvokingUser{entry->pw_uid, entry->pw_gid, entry->pw_name, entry->pw_dir};
}

std::optional<InvokingUser> find_account(std::string_view text, bool allow_name, std::string& error) {
    std::array<char, 16384> buffer{};
    passwd storage{};
    passwd* found = nullptr;
    if (const auto uid = parse_user_id(text)) {
        getpwuid_r(*uid, &storage, buffer.data(), buffer.size(), &found);
    } else if (allow_name && !text.empty()) {
        getpwnam_r(std::string(text).c_str(), &storage, buffer.data(), buffer.size(), &found);
    } else {
        error = "'" + std::string(text) + "' is not a valid user id";
        return std::nullopt;
    }
    return read_account(found, text, error);
}

// The rest of "Key:<blanks>value", or nullopt when the key is missing.
std::optional<std::string> status_value(const std::string& status, std::string_view key) {
    std::istringstream lines(status);
    std::string line;
    while (std::getline(lines, line)) {
        if (line.size() > key.size() && line.compare(0, key.size(), key) == 0 && line[key.size()] == ':') {
            return line.substr(key.size() + 1);
        }
    }
    return std::nullopt;
}

bool all_four_equal(const std::optional<std::string>& value, uint32_t expected) {
    if (!value) return false;
    std::istringstream fields(*value);
    uint32_t id = 0;
    int count = 0;
    while (fields >> id) {
        if (id != expected) return false;
        ++count;
    }
    return count == 4 && fields.eof();
}

bool is_all_zero(const std::optional<std::string>& value) {
    if (!value) return false;
    const size_t start = value->find_first_not_of(" \t");
    return start != std::string::npos && value->find_first_not_of('0', start) == std::string::npos;
}

} // namespace

std::optional<uid_t> parse_user_id(std::string_view text) noexcept {
    uid_t uid = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), uid);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) return std::nullopt;
    if (uid == 0 || uid == std::numeric_limits<uid_t>::max()) return std::nullopt;
    return uid;
}

std::optional<InvokingUser> select_invoking_user(const LaunchIdentity& identity, std::string& error) {
    if (identity.run_as) return find_account(*identity.run_as, true, error);
    if (identity.sudo_uid != nullptr) return find_account(identity.sudo_uid, false, error);
    if (identity.pkexec_uid != nullptr) return find_account(identity.pkexec_uid, false, error);
    error = "started as root without sudo or pkexec: add --run-as USER to name the account to continue as";
    return std::nullopt;
}

RunAsOption take_run_as_option(int& argc, char** argv) {
    constexpr std::string_view NAME = "--run-as";
    RunAsOption option;
    int kept = 0;
    for (int i = 0; i < argc; ++i) {
        const std::string_view word = argv[i];
        if (i > 0 && word == NAME) {
            option.valid = option.valid && i + 1 < argc;
            if (i + 1 < argc) option.user = argv[++i];
        } else if (i > 0 && word.starts_with(NAME) && word[NAME.size()] == '=') {
            option.user = std::string(word.substr(NAME.size() + 1));
        } else {
            argv[kept++] = argv[i];
        }
    }
    argc = kept;
    argv[kept] = nullptr;
    if (option.user && option.user->empty()) option.valid = false;
    return option;
}

bool is_information_command(int argc, const char* const* argv) noexcept {
    constexpr std::array<std::string_view, 5> FLAGS{"--help", "-h", "--version", "-V", "--dump-effective-config"};
    if (argc > 1 && is_check_command(argv[1])) return true;
    for (int i = 1; i < argc; ++i) {
        if (std::find(FLAGS.begin(), FLAGS.end(), std::string_view(argv[i])) != FLAGS.end()) return true;
    }
    return false;
}

bool is_environment_allowed(std::string_view name) noexcept {
    constexpr std::array<std::string_view, 12> ALLOWED{
        "TERM", "COLORTERM", "NO_COLOR", "LANG", "LANGUAGE", "TZ", "DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY",
        "XDG_RUNTIME_DIR", "XDG_SESSION_TYPE", "XDG_CURRENT_DESKTOP"};
    return name.starts_with("LC_") || std::find(ALLOWED.begin(), ALLOWED.end(), name) != ALLOWED.end();
}

bool scrub_environment() {
    std::vector<std::pair<std::string, std::string>> kept;
    for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
        const std::string_view text = *entry;
        const size_t equals = text.find('=');
        if (equals != std::string_view::npos && is_environment_allowed(text.substr(0, equals))) {
            kept.emplace_back(text.substr(0, equals), text.substr(equals + 1));
        }
    }
    kept.emplace_back("PATH", "/usr/local/bin:/usr/bin:/bin");
    return clearenv() == 0 && std::all_of(kept.begin(), kept.end(), [](const auto& item) {
        return setenv(item.first.c_str(), item.second.c_str(), 1) == 0;
    });
}

bool set_account_variables(const InvokingUser& user) {
    return setenv("HOME", user.home.c_str(), 1) == 0 && setenv("USER", user.name.c_str(), 1) == 0 &&
           setenv("LOGNAME", user.name.c_str(), 1) == 0;
}

std::string find_privilege_leftover(std::istream& status, const InvokingUser& user) {
    const std::string text{std::istreambuf_iterator<char>(status), std::istreambuf_iterator<char>()};
    if (!all_four_equal(status_value(text, "Uid"), user.uid)) return "Uid is not fully switched";
    if (!all_four_equal(status_value(text, "Gid"), user.gid)) return "Gid is not fully switched";
    for (const char* set : {"CapInh", "CapPrm", "CapEff", "CapBnd", "CapAmb"}) {
        if (!is_all_zero(status_value(text, set))) return std::string(set) + " is not empty";
    }
    const auto no_new_privs = status_value(text, "NoNewPrivs");
    if (!no_new_privs || *no_new_privs != "\t1") return "NoNewPrivs is not set";
    return {};
}

} // namespace stuttometer::linux_port
