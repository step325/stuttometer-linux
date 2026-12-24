#pragma once

// What the BPF programs report: the target and the shortest durations of interest.

#include <cstdint>
#include <string_view>

#include <linux/types.h>

#include "stt_abi.h"

namespace stuttometer::linux_port {

// Below the durations set here an event cannot explain a stutter.
stt_config make_filter(uint32_t tgid) noexcept;

// Puts the start of a target name into the filter the way the kernel side compares it.
void set_wanted_name(stt_config& config, std::string_view target) noexcept;

} // namespace stuttometer::linux_port
