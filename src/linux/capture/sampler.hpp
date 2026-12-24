#pragma once

// Slow signals that the kernel offers only as counters in files.

#include <cstdint>
#include <istream>
#include <optional>
#include <string>
#include <vector>

#include "stuttometer/event_types.hpp"

namespace stuttometer::linux_port {

// Value of "VmSwap: <n> kB" in bytes; nullopt when the line is missing or malformed.
std::optional<uint64_t> parse_swapped_bytes(std::istream& status);

// Memory of the target pushed out to swap: the counterpart of a working set trim.
class SwapSampler {
public:
    // A record when more of the process was swapped out since the previous call.
    std::optional<EtwEventRecord> sample(uint32_t pid, uint64_t now_ns, const std::string& proc_root = "/proc");

private:
    uint32_t pid_{0};
    uint64_t previous_bytes_{0};
};

// Time spent throttled, as counted by Intel CPUs. Other machines have no such files.
class ThermalSampler {
public:
    explicit ThermalSampler(const std::string& cpu_root = "/sys/devices/system/cpu");
    bool is_available() const noexcept { return !counters_.empty(); }
    std::vector<EtwEventRecord> sample(uint64_t now_ns);

private:
    struct Counter {
        std::string path;
        uint32_t cpu{0};
        uint64_t previous_ms{0};
    };
    std::vector<Counter> counters_;
};

} // namespace stuttometer::linux_port
