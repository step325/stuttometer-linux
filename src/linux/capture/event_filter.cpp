#include "linux/capture/event_filter.hpp"

#include <algorithm>
#include <cstring>

#include <unistd.h>

namespace stuttometer::linux_port {

namespace {

constexpr uint64_t MS = 1'000'000;

} // namespace

stt_config make_filter(uint32_t tgid) noexcept {
    stt_config config{};
    config.target_tgid = tgid;
    config.self_tgid = static_cast<uint32_t>(getpid());
    config.min_softirq_ns = 20'000;
    config.min_hardirq_ns = 20'000;
    config.min_sched_ns = 1 * MS;
    config.min_iowait_ns = 50'000;
    config.min_block_ns = 1 * MS;
    config.min_fault_ns = 20'000;
    config.min_stall_ns = 20'000;
    config.min_pipeline_ns = 100'000;
    return config;
}

void set_wanted_name(stt_config& config, std::string_view target) noexcept {
    const std::string_view name = target.substr(target.find_last_of("/\\:") + 1);
    config.wanted_length = static_cast<__u32>(std::min(name.size(), sizeof(config.wanted_name) - 1));
    std::memset(config.wanted_name, 0, sizeof(config.wanted_name));
    std::transform(name.begin(), name.begin() + config.wanted_length, config.wanted_name,
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; });
}

} // namespace stuttometer::linux_port
