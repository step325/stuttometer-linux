// "stuttometer --config <file>" (src/cli_parser.cpp): the input is the file. A bad file must end
// in a usage error, never in an exception, and an accepted one must respect every range.
#include "fuzz_common.hpp"
#include "stuttometer/cli_parser.hpp"

#include <array>
#include <sstream>

#include <sys/mman.h>
#include <unistd.h>

using namespace stuttometer;

namespace {

bool is_within(double value, double low, double high) { return value >= low && value <= high; }  // false for NaN

void check_limits(const CliConfig& config) {
    FUZZ_CHECK(is_within(config.window_pre_ms, 50, 1000) && is_within(config.window_post_ms, 0, 200));
    FUZZ_CHECK(is_within(config.cooldown_ms, 100, 10000) && is_within(config.present_threshold_ms, 2, 200));
    FUZZ_CHECK(is_within(config.buffer_slots, MIN_BUFFER_SLOTS, MAX_BUFFER_SLOTS));
    FUZZ_CHECK(is_within(config.dpc_threshold_us, 100, 50000) && is_within(config.isr_threshold_us, 50, 50000));
    FUZZ_CHECK(is_within(config.disk_threshold_ms, 1, 1000) && is_within(config.cswitch_preempt_ms, 1, 500));
    FUZZ_CHECK(is_within(config.smi_severity_threshold_ms, 10, 100));
    FUZZ_CHECK(is_within(config.spike_multiplier, 1.2, 10) && is_within(config.min_spike_delta_ms, 1, 50));
    FUZZ_CHECK(is_within(config.judder_swing_ratio, 0.1, 1) && is_within(config.judder_min_alternations, 1, 50));
    FUZZ_CHECK(is_within(config.dwm_min_missed_vblanks, 1, 50));
    FUZZ_CHECK(is_within(config.kernel_frame_stall_min_missed_vblanks, 1, 50));
    FUZZ_CHECK(config.target_process_name.size() <= 260);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    static const int fd = memfd_create("fuzz_config", MFD_CLOEXEC);
    static const std::string path = "/proc/self/fd/" + std::to_string(fd);
    FUZZ_CHECK(fd >= 0 && ftruncate(fd, 0) == 0);
    FUZZ_CHECK(pwrite(fd, data, size, 0) == static_cast<ssize_t>(size));

    const std::array<const char*, 4> argv{"stuttometer", "--config", path.c_str(), "--dump-effective-config"};
    CliConfig config;
    std::ostringstream out;
    std::ostringstream err;
    const CliParseResult result = parse_cli_args(static_cast<int>(argv.size()), argv.data(), config, out, err);
    FUZZ_CHECK(result != CliParseResult::OK);  // the dump option always ends the program
    if (result == CliParseResult::ERROR_USAGE) FUZZ_CHECK(!err.str().empty());
    if (result == CliParseResult::EXIT_HANDLED) check_limits(config);
    return 0;
}
