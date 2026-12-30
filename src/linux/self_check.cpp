// "--self-check" on Linux: what was loaded, what is left of the privileges, what will work.
#include <fstream>
#include <iomanip>
#include <ostream>

#include <pwd.h>
#include <unistd.h>

#include "linux/capture/compositor.hpp"
#include "linux/capture/bpf_programs.hpp"
#include "linux/capture/vk_offsets.hpp"
#include "linux/platform_internal.hpp"
#include "linux/privileges.hpp"
#include "stuttometer/etw_session.hpp"
#include "stuttometer/version.hpp"

namespace stuttometer {

namespace {

using namespace linux_port;

struct SubsystemCheck {
    Subsystem subsystem;
    const char* purpose;
    bool required;
};

constexpr std::array<SubsystemCheck, SUBSYSTEM_COUNT> CHECKS{{
    {Subsystem::FRAMES, "frames and pipeline compilation", true},
    {Subsystem::PROCESS, "process start and exit", true},
    {Subsystem::SCHED, "context switches", true},
    {Subsystem::IRQ, "interrupts and soft interrupts", true},
    {Subsystem::BLOCK, "disk requests", true},
    {Subsystem::MEMORY, "page faults and memory pressure", true},
    {Subsystem::AUDIO, "ALSA underruns", false},
    {Subsystem::PRESENT, "frames without touching the game, NVIDIA only", false},
}};

void print_line(std::ostream& out, const char* tag, std::string_view what, const std::string& detail) {
    out << "  [" << tag << "] " << what;
    if (!detail.empty()) out << ": " << detail;
    out << "\n";
}

bool check_privileges(std::ostream& out) {
    const passwd* account = getpwuid(getuid());
    std::ifstream status("/proc/self/status");
    const std::string leftover = find_privilege_leftover(
        status, {getuid(), getgid(), account != nullptr ? account->pw_name : "", ""});
    const std::string user = account != nullptr ? account->pw_name : std::to_string(getuid());
    if (getuid() != 0 && leftover.empty()) {
        print_line(out, " OK ", "privileges", "running as " + user + ", all capability sets empty, no_new_privs set");
        return true;
    }
    print_line(out, "FAIL", "privileges", leftover.empty() ? "still root" : leftover);
    return false;
}

bool check_programs(std::ostream& out, BpfPrograms& programs) {
    bool usable = true;
    for (const SubsystemCheck& check : CHECKS) {
        const std::string name = std::string("BPF ") + subsystem_name(check.subsystem) + " (" + check.purpose + ")";
        // Attaching proves that the hooks exist in this kernel; nothing reads the events here.
        const bool attached = programs.attach(check.subsystem);
        programs.detach(check.subsystem);
        if (attached) {
            print_line(out, " OK ", name, "");
        } else {
            print_line(out, check.required ? "FAIL" : "WARN", name, programs.last_error(check.subsystem));
            usable = usable && !check.required;
        }
    }
    const std::string readable = programs.find_readable_private_map();
    if (readable.empty()) {
        print_line(out, " OK ", "BPF tables", "closed to this process");
    } else {
        print_line(out, "FAIL", "BPF tables", "this process can read " + readable);
    }
    return usable && readable.empty();
}

void check_drivers(std::ostream& out) {
    const DriverOffsets drivers = query_driver_offsets(driver_probe_path(), std::chrono::seconds(5), -1);
    if (!drivers.error.empty()) {
        print_line(out, "WARN", "Vulkan drivers", drivers.error + "; start stuttometer before the game");
        return;
    }
    for (const std::string& gpu : drivers.gpus) print_line(out, " OK ", "GPU", gpu);
    for (const DriverFile& file : drivers.files) {
        print_line(out, " OK ", "driver functions", std::to_string(file.sites.size()) + " in " + file.path);
    }
}

void check_environment(std::ostream& out) {
    const DisplayRefreshInfo display = query_display_refresh_info();
    std::ostringstream rate;
    rate << std::fixed << std::setprecision(2) << display.refresh_rate_hz << " Hz";
    print_line(out, display.query_succeeded ? " OK " : "WARN", "display",
               display.query_succeeded ? rate.str() : "refresh rate unknown, 60 Hz assumed");
    const uint32_t compositor = find_compositor_pid();
    print_line(out, "INFO", "compositor", compositor != 0 ? get_process_name_by_pid(compositor) : "none recognised");
    const EtwSessionConfig available = without_absent_providers(EtwSessionConfig{});
    print_line(out, "INFO", "thermal throttling counters", available.enable_processor_power ? "present" : "absent");
}

} // namespace

bool run_environment_self_check(std::ostream& out) {
    out << "Stuttometer v" << TOOL_VERSION << " self-check\n";
    print_line(out, is_supported_windows_build() ? " OK " : "WARN", "kernel", get_os_build_string());
    if (linux_impl::may_miss_threads(linux_impl::kernel_release())) {
        print_line(out, "WARN", "frames", "this kernel may show only those of the main thread of a game, so often none. "
                                          "Fixed in Linux 6.6.35 and 6.9.5");
    }
    BpfPrograms* programs = BpfPrograms::instance();
    if (programs == nullptr) {
        print_line(out, "FAIL", "BPF programs", "not loaded, root is needed");
        print_privilege_help(out);
        return false;
    }
    const bool dropped = check_privileges(out);
    const bool usable = check_programs(out, *programs);
    check_drivers(out);
    check_environment(out);
    out << (dropped && usable ? "Result: ready to capture.\n" : "Result: capture is not possible or incomplete.\n");
    return dropped && usable;
}

} // namespace stuttometer
