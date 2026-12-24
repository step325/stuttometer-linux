#pragma once

// Privilege handling of the Linux build: identify the invoking user, load the BPF
// programs as root, then give up every privilege before reading any other input.

#include <istream>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>

#include <sys/types.h>

namespace stuttometer::linux_port {

struct InvokingUser {
    uid_t uid{0};
    gid_t gid{0};
    std::string name;
    std::string home;
};

struct LaunchIdentity {
    const char* sudo_uid{nullptr};    // SUDO_UID
    const char* pkexec_uid{nullptr};  // PKEXEC_UID
    std::optional<std::string_view> run_as;
};

struct RunAsOption {
    bool valid{true};
    std::optional<std::string> user;
};

// Decimal, not zero, below the reserved (uid_t)-1.
std::optional<uid_t> parse_user_id(std::string_view text) noexcept;

// Picks the account to continue as. Group and home come from passwd, never from the environment.
std::optional<InvokingUser> select_invoking_user(const LaunchIdentity& identity, std::string& error);

// Removes "--run-as USER" from argv: the shared command line parser does not know it.
RunAsOption take_run_as_option(int& argc, char** argv);

// Commands that only print text and need no kernel programs.
bool is_information_command(int argc, const char* const* argv) noexcept;

bool is_environment_allowed(std::string_view name) noexcept;

// Keeps only allowed variables and sets PATH.
bool scrub_environment();
// HOME, USER and LOGNAME.
bool set_account_variables(const InvokingUser& user);

// Irreversible. Returns an empty string on success, otherwise the step that failed.
std::string drop_privileges(const InvokingUser& user);

// Reads a /proc/<pid>/status stream; empty when nothing privileged is left.
std::string find_privilege_leftover(std::istream& status, const InvokingUser& user);

// Runs the whole start sequence. A value is an exit code: the caller must return it.
std::optional<int> bootstrap_privileges(int& argc, char** argv);

void print_privilege_help(std::ostream& out);

} // namespace stuttometer::linux_port
