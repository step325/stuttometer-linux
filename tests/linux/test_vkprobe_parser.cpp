// Output of the driver probe helper: strict grammar, limits, process handling, samplers.
// No existing test covers a helper process or these counters.
#include "test_common.hpp"
#include "linux/capture/sampler.hpp"
#include "linux/capture/vk_offsets.hpp"
#include "linux/terminal_filter.hpp"

#include <filesystem>
#include <fstream>

#include <fcntl.h>
#include <sys/eventfd.h>
#include <unistd.h>

using namespace stuttometer;
using namespace stuttometer::linux_port;

static const std::string VALID =
    "stt-vkprobe 1\ngpu Fake GPU\nsite 1 39 100 4096 /usr/lib/a b.so\nsite 4 39 100 8192 /usr/lib/a b.so\n"
    "site 1 39 200 64 /usr/lib/c.so\nend\n";

static void test_grammar() {
    DriverOffsets result;
    STUTTO_ASSERT(parse_driver_offsets(VALID, result));
    STUTTO_ASSERT(result.gpus.size() == 1 && result.gpus[0] == "Fake GPU" && result.files.size() == 2);
    STUTTO_ASSERT(result.files[0].path == "/usr/lib/a b.so" && result.files[0].sites.size() == 2);
    STUTTO_ASSERT(result.files[0].sites[1].api == STT_API_VK_GRAPHICS_PIPELINE);
    STUTTO_ASSERT(result.files[1].inode == 200 && result.files[1].sites[0].file_offset == 64);

    // Drivers choose their names. The reader keeps UTF-8 as it is; main() filters what reaches the terminal.
    STUTTO_ASSERT(parse_driver_offsets("stt-vkprobe 1\ngpu a\xc2\x9b" "31m\nend\n", result));
    STUTTO_ASSERT(without_control_characters(result.gpus.at(0)) == "a?31m");

    const auto rejected = [](const std::string& body) {
        DriverOffsets untouched;
        const bool accepted = parse_driver_offsets("stt-vkprobe 1\n" + body, untouched);
        return !accepted && untouched.files.empty() && untouched.gpus.empty();
    };
    for (const char* body : {
             "", "end", "site 1 39 100 4096 /a\n",                                    // truncated
             "site 1 39 100 4096 a\nend\n", "site 1 39 100 4096 \nend\n",             // path
             "site 1 39 100 0 /a\nend\n", "site 1 39 0 4096 /a\nend\n",               // zero
             "site 1 39 100 1099511627776 /a\nend\n",                                 // offset too large
             "site 1 39 100 -1 /a\nend\n", "site 1 39 100 0x10 /a\nend\n",
             "site 0 39 100 4096 /a\nend\n", "site 6 39 100 4096 /a\nend\n", "site 99 39 100 4096 /a\nend\n",
             "site 1 39 99999999999999999999 4096 /a\nend\n", "site 1 39 100 4096 /a\x1b[2J\nend\n",
             "other line\nend\n", "end\nend\n", "end\nsite 1 39 100 4096 /a\n"}) {
        STUTTO_ASSERT_MSG(rejected(body), body);
    }
    STUTTO_ASSERT(!parse_driver_offsets("stt-vkprobe 2\nend\n", result));
    std::string many;
    for (int i = 0; i < 65; ++i) many += "site 1 39 100 4096 /a\n";
    STUTTO_ASSERT(rejected(many + "end\n"));
    STUTTO_ASSERT(rejected("site 1 39 100 4096 /" + std::string(5000, 'a') + "\nend\n"));
}

static void test_merge() {
    DriverOffsets first, second, failed;
    STUTTO_ASSERT(parse_driver_offsets(VALID, first));
    STUTTO_ASSERT(parse_driver_offsets("stt-vkprobe 1\ngpu Fake GPU\ngpu Other\nsite 5 39 100 12288 /usr/lib/a b.so\n"
                                       "site 1 39 100 4096 /usr/lib/a b.so\nsite 1 39 300 64 /usr/lib/d.so\nend\n", second));
    failed.error = "no usable Vulkan driver";
    merge_driver_offsets(first, second);
    merge_driver_offsets(first, failed);
    STUTTO_ASSERT(first.error.empty() && first.gpus.size() == 2 && first.files.size() == 3);
    STUTTO_ASSERT(first.files[0].sites.size() == 3);
    DriverOffsets nothing;
    merge_driver_offsets(nothing, failed);
    STUTTO_ASSERT(nothing.error == failed.error);
    merge_driver_offsets(nothing, second);
    STUTTO_ASSERT(nothing.error.empty() && nothing.files.size() == 2);
}

static std::string write_script(const std::filesystem::path& dir, const std::string& body) {
    const std::string path = dir / "helper.sh";
    std::ofstream(path) << "#!/bin/sh\n" << body;
    std::filesystem::permissions(path, std::filesystem::perms::owner_all);
    return path;
}

static void test_process(const std::filesystem::path& dir) {
    using std::chrono::milliseconds;
    unsetenv("DISPLAY");
    setenv("LD_AUDIT_TEST_MARKER", "leaked", 1);
    const auto run = [&](const std::string& body, milliseconds timeout = milliseconds(10000), int cancel = -1) {
        return query_driver_offsets(write_script(dir, body), timeout, cancel);
    };
    const std::string print = "cat <<'X'\n" + VALID + "X\n";
    STUTTO_ASSERT_MSG(run(print).files.size() == 2, run(print).error);
    // Neither the environment nor a descriptor is passed on, not even one without close-on-exec.
    STUTTO_ASSERT_MSG(run("[ -z \"$LD_AUDIT_TEST_MARKER\" ] || exit 3\n" + print).error.empty(), "environment");
    STUTTO_ASSERT(dup2(1, 77) == 77);
    STUTTO_ASSERT_MSG(run("[ ! -e /proc/$$/fd/77 ] || exit 3\n" + print).error.empty(), "descriptors");
    close(77);
    STUTTO_ASSERT(!run("exit 1\n").error.empty());
    STUTTO_ASSERT(!run("echo garbage\n").error.empty());
    STUTTO_ASSERT(run("yes 'gpu x' | head -c 200000\n").error.find("too much") != std::string::npos);
    STUTTO_ASSERT(run("exec sleep 60\n", milliseconds(200)).error.find("timed out") != std::string::npos);
    // Output complete, but the process stays: a driver may hang in its exit handlers.
    const std::string stay = print + "exec >&-\nexec sleep 20\n";
    const auto begun = std::chrono::steady_clock::now();
    STUTTO_ASSERT(run(stay, milliseconds(500)).error.find("timed out") != std::string::npos);
    const int cancel = eventfd(1, EFD_CLOEXEC);
    STUTTO_ASSERT(run("exec sleep 60\n", milliseconds(60000), cancel).error == "cancelled");
    STUTTO_ASSERT(run(stay, milliseconds(60000), cancel).error == "cancelled");
    STUTTO_ASSERT(std::chrono::steady_clock::now() - begun < std::chrono::seconds(10));
    close(cancel);
    STUTTO_ASSERT(!query_driver_offsets("relative/path", milliseconds(100), -1).error.empty());
    STUTTO_ASSERT(!query_driver_offsets("/nonexistent/helper", milliseconds(100), -1).error.empty());
    STUTTO_ASSERT(driver_probe_path().starts_with("/") && driver_probe_path().ends_with("/stuttometer-vkprobe"));
}

static void write_file(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path) << text;
}

static void test_samplers(const std::filesystem::path& dir) {
    const auto swapped = [&](const std::string& pid, const std::string& line) {
        write_file(dir / pid / "status", "Name:\tgame\n" + line + "Threads:\t1\n");
    };
    SwapSampler swap;
    swapped("7", "VmSwap:\t    1024 kB\n");
    STUTTO_ASSERT(!swap.sample(7, 1, dir));  // what was swapped before we looked is not news
    swapped("7", "VmSwap:\t    9216 kB\n");
    const auto trim = swap.sample(7, 2, dir);
    STUTTO_ASSERT(trim && trim->auxiliary_data == 8ULL << 20 && trim->pid == 7 && trim->event_id == 5);
    STUTTO_ASSERT(trim->flags == EventFlags::MEM_WS_TRIM_OUTSWAP && trim->qpc_timestamp == 2);
    swapped("7", "VmSwap:\t    100 kB\n");
    STUTTO_ASSERT(!swap.sample(7, 3, dir));
    swapped("8", "VmSwap:\t    99999 kB\n");
    STUTTO_ASSERT(!swap.sample(8, 4, dir));  // another process starts from its own value
    for (const char* line : {"", "VmSwap:\n", "VmSwap: x kB\n", "VmSwap: 5 MB\n", "VmSwap: 99999999999999999999 kB\n"}) {
        std::istringstream in(line);
        STUTTO_ASSERT_MSG(!parse_swapped_bytes(in), line);
    }

    const auto cpu = dir / "cpus";
    std::filesystem::create_directories(cpu / "cpu0");
    STUTTO_ASSERT(!ThermalSampler(cpu).is_available());  // AMD: no such counters
    write_file(cpu / "cpu1/thermal_throttle/core_throttle_total_time_ms", "500\n");
    ThermalSampler thermal(cpu);
    STUTTO_ASSERT(thermal.is_available() && thermal.sample(1).empty());
    write_file(cpu / "cpu1/thermal_throttle/core_throttle_total_time_ms", "1700\n");
    const auto hot = thermal.sample(2);
    STUTTO_ASSERT(hot.size() == 1 && hot[0].auxiliary_data == 2 && hot[0].cpu_index == 1 && hot[0].event_id == 37);
    STUTTO_ASSERT(thermal.sample(3).empty());
    write_file(cpu / "cpu1/thermal_throttle/core_throttle_total_time_ms", "1701\n");
    STUTTO_ASSERT(thermal.sample(4).empty());  // 1 ms explains no stutter
    write_file(cpu / "cpu1/thermal_throttle/core_throttle_total_time_ms", "1741\n");
    STUTTO_ASSERT(thermal.sample(5).size() == 1);
}

int main() {
    std::cout << "=== Stuttometer Linux driver probe and sampler tests ===\n";
    std::string dir = std::filesystem::temp_directory_path() / "stt_vkprobe_XXXXXX";
    if (mkdtemp(dir.data()) == nullptr) return 1;
    int code = 0;
    try {
        test_grammar();
        test_merge();
        test_process(dir);
        test_samplers(dir);
        std::cout << "All tests PASSED.\n";
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        code = 1;
    }
    std::filesystem::remove_all(dir);
    return code;
}
