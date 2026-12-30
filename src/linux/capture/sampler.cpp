#include "linux/capture/sampler.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

namespace stuttometer::linux_port {

namespace {

constexpr uint16_t WORKING_SET_OUTSWAP_ID = 5;
constexpr uint16_t THERMAL_THROTTLE_ID = 37;
constexpr uint64_t MIN_THROTTLED_MS = 10;  // of the 100 ms between two samples: less cannot be a stutter
constexpr uint32_t MAX_CPUS = 1024;

std::optional<uint64_t> read_counter(const std::string& path) {
    std::ifstream file(path);
    uint64_t value = 0;
    return file >> value ? std::optional(value) : std::nullopt;
}

EtwEventRecord sampled_record(EventCategory category, uint16_t event_id, uint64_t now_ns, uint64_t amount) noexcept {
    EtwEventRecord record{};
    record.qpc_timestamp = now_ns;
    record.auxiliary_data = amount;
    record.category = static_cast<uint16_t>(category);
    record.event_id = event_id;
    return record;
}

} // namespace

std::optional<uint64_t> parse_swapped_bytes(std::istream& status) {
    std::string line;
    while (std::getline(status, line)) {
        if (!line.starts_with("VmSwap:")) continue;
        std::istringstream fields(line.substr(7));
        uint64_t kib = 0;
        std::string unit;
        if (!(fields >> kib >> unit) || unit != "kB" || kib > (UINT64_MAX >> 10)) return std::nullopt;
        return kib << 10;
    }
    return std::nullopt;
}

std::optional<EtwEventRecord> SwapSampler::sample(uint32_t pid, uint64_t now_ns, const std::string& proc_root) {
    std::ifstream status(proc_root + "/" + std::to_string(pid) + "/status");
    const auto bytes = parse_swapped_bytes(status);
    if (!bytes) return std::nullopt;
    const bool is_first = pid != pid_;
    const uint64_t previous = std::exchange(previous_bytes_, *bytes);
    pid_ = pid;
    if (is_first || *bytes <= previous) return std::nullopt;
    EtwEventRecord record =
        sampled_record(EventCategory::MEM_WORKING_SET_TRIM, WORKING_SET_OUTSWAP_ID, now_ns, *bytes - previous);
    record.pid = pid;
    record.flags = EventFlags::MEM_WS_TRIM_OUTSWAP;
    return record;
}

ThermalSampler::ThermalSampler(const std::string& cpu_root) {
    for (uint32_t cpu = 0; cpu < MAX_CPUS; ++cpu) {
        const std::string dir = cpu_root + "/cpu" + std::to_string(cpu);
        std::error_code error;
        if (!std::filesystem::exists(dir, error)) break;
        for (const char* name : {"core_throttle_total_time_ms", "package_throttle_total_time_ms"}) {
            const std::string path = dir + "/thermal_throttle/" + name;
            if (const auto value = read_counter(path)) counters_.push_back({path, cpu, *value});
        }
    }
}

std::vector<EtwEventRecord> ThermalSampler::sample(uint64_t now_ns) {
    std::vector<EtwEventRecord> records;
    for (Counter& counter : counters_) {
        const auto value = read_counter(counter.path);
        if (!value) continue;
        const uint64_t previous = std::exchange(counter.previous_ms, *value);
        if (*value < previous + MIN_THROTTLED_MS) continue;
        // Windows reports whole seconds: round up so that a short episode is not zero.
        EtwEventRecord record = sampled_record(EventCategory::THERMAL_THROTTLE, THERMAL_THROTTLE_ID, now_ns,
                                               (*value - previous + 999) / 1000);
        record.cpu_index = static_cast<uint8_t>(std::min<uint32_t>(counter.cpu, 255U));
        records.push_back(record);
    }
    return records;
}

} // namespace stuttometer::linux_port
