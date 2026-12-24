// The part of the start sequence that changes the process. Runs single threaded,
// before command line parsing.
#include "linux/privileges.hpp"
#include "linux/capture/bpf_programs.hpp"
#include "linux/platform_internal.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>

#include <fcntl.h>
#include <grp.h>
#include <linux/capability.h>
#include <sys/auxv.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace stuttometer::linux_port {

namespace {

constexpr uid_t NOBODY = 65534;  // the overflow id: owns nothing

std::string failed_step(const char* step) {
    return std::string(step) + ": " + std::strerror(errno);
}

bool clear_bounding_set() noexcept {
    int capability = 0;
    while (prctl(PR_CAPBSET_READ, capability, 0, 0, 0) >= 0) {
        if (prctl(PR_CAPBSET_DROP, capability, 0, 0, 0) != 0) return false;
        ++capability;
    }
    return capability > CAP_BPF;  // the kernel answered for every capability it knows
}

bool clear_capability_sets() noexcept {
    __user_cap_header_struct header{_LINUX_CAPABILITY_VERSION_3, 0};
    __user_cap_data_struct empty[_LINUX_CAPABILITY_U32S_3]{};
    return prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_CLEAR_ALL, 0, 0, 0) == 0 && syscall(SYS_capset, &header, empty) == 0;
}

// Files opened later must never land on descriptors 0 to 2.
bool ensure_standard_descriptors() noexcept {
    for (int fd = 0; fd <= 2; ++fd) {
        if (fcntl(fd, F_GETFD) == -1 && open("/dev/null", O_RDWR) != fd) return false;
    }
    return true;
}

// A copy: the environment is cleared before the value is used.
std::optional<std::string> read_variable(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? std::optional<std::string>(value) : std::nullopt;
}

int refuse(std::string_view reason, int code = 1) {
    std::cerr << "error: [STUTTOMETER] " << reason << ".\n";
    return code;
}

std::optional<int> continue_as(const InvokingUser& user, bool needs_programs) {
    umask(077);  // reports name processes and files: they are for this user only
    if (!set_account_variables(user)) return refuse("Cannot set the environment");
    if (needs_programs) BpfPrograms::load_instance(user.uid);

    const std::string failure = drop_privileges(user);
    if (!failure.empty()) return refuse("Cannot give up root privileges (" + failure + ")");
    const BpfPrograms* programs = BpfPrograms::instance();
    linux_impl::set_tracing_ready(programs != nullptr && programs->is_any_loaded());
    return std::nullopt;
}

} // namespace

std::string drop_privileges(const InvokingUser& user) {
    if (!clear_bounding_set()) return failed_step("bounding set");
    if (initgroups(user.name.c_str(), user.gid) != 0) return failed_step("initgroups");
    if (setresgid(user.gid, user.gid, user.gid) != 0) return failed_step("setresgid");
    if (setresuid(user.uid, user.uid, user.uid) != 0) return failed_step("setresuid");
    if (!clear_capability_sets()) return failed_step("capability sets");
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return failed_step("no_new_privs");
    if (prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) != 0) return failed_step("dumpable");

    std::ifstream status("/proc/self/status");
    std::string leftover = find_privilege_leftover(status, user);
    if (!leftover.empty()) return leftover;
    if (prctl(PR_GET_DUMPABLE, 0, 0, 0, 0) != 0) return "the process is still dumpable";
    if (setuid(0) == 0) return "root could be regained";
    return {};
}

std::optional<int> bootstrap_privileges(int& argc, char** argv) {
    if (!ensure_standard_descriptors()) return 1;
    if (getuid() != geteuid() || getgid() != getegid() || getauxval(AT_SECURE) != 0) {
        return refuse("Refusing to run setuid, setgid or with file capabilities: use sudo");
    }
    const RunAsOption run_as = take_run_as_option(argc, argv);
    if (!run_as.valid) return refuse("--run-as needs a user name", 2);
    if (geteuid() != 0) return std::nullopt;  // information commands work, capture explains itself

    // From here on root acts: nothing inherited but the arguments and who asked.
    if (close_range(3, ~0U, 0) != 0) return refuse("Cannot close inherited files");
    const std::optional<std::string> sudo_uid = read_variable("SUDO_UID");
    const std::optional<std::string> pkexec_uid = read_variable("PKEXEC_UID");
    if (!scrub_environment()) return refuse("Cannot reset the environment");

    std::string error;
    auto user = select_invoking_user({sudo_uid ? sudo_uid->c_str() : nullptr,
                                            pkexec_uid ? pkexec_uid->c_str() : nullptr, run_as.user}, error);
    const bool only_information = is_information_command(argc, argv);
    // --version and --help answer a root shell too, but not as root.
    if (!user && only_information && !run_as.user) user = InvokingUser{NOBODY, NOBODY, "nobody", "/"};
    if (!user) return refuse("Cannot tell which user to continue as: " + error);
    return continue_as(*user, !only_information);
}

void print_privilege_help(std::ostream& out) {
    if (const BpfPrograms* programs = BpfPrograms::instance()) {  // root was there: the kernel said no
        out << "error: [STUTTOMETER] This kernel accepted none of the BPF programs. First reason: "
            << programs->last_error(Subsystem::FRAMES) << ".\nRun --self-check for the whole list.\n";
        return;
    }
    out << "\nerror: [STUTTOMETER] Capture needs to be started with sudo.\n"
           "Root is used only to load the BPF programs. Stuttometer then becomes your own user again,\n"
           "without any capability, before it reads options, files or the game.\n\n"
           "To check this system:   sudo stuttometer --self-check\n"
           "To capture a game:      sudo stuttometer --target-process GAME [OPTIONS]\n"
           "From a root shell:      stuttometer --run-as USER [OPTIONS]\n\n";
}

} // namespace stuttometer::linux_port
