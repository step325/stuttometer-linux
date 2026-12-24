#pragma once

// Where the installed Vulkan drivers keep the functions that games call. Games get those
// pointers from vkGetDeviceProcAddr, which skips every exported symbol, so the separate
// program stuttometer-vkprobe asks the drivers and prints file and offset.

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "linux/capture/bpf_programs.hpp"

namespace stuttometer::linux_port {

struct DriverFile {
    uint64_t device{0};  // st_dev and st_ino as seen by the helper
    uint64_t inode{0};
    std::string path;
    std::vector<CallSite> sites;
};

struct DriverOffsets {
    std::vector<std::string> gpus;
    std::vector<DriverFile> files;
    std::string error;  // empty on success
};

// Strict: one malformed line rejects the whole output.
bool parse_driver_offsets(std::string_view output, DriverOffsets& result);

// Absolute path of the helper, next to the running executable; empty when unknown.
std::string driver_probe_path();

// Adds what found knows and result does not. An error stays only when nothing was found.
void merge_driver_offsets(DriverOffsets& result, const DriverOffsets& found);

// Runs the helper twice, with and without access to the display: the NVIDIA driver serves
// programs connected to an X server from another library than the rest. timeout is per run;
// cancel_fd (or -1) ends the wait early.
DriverOffsets query_driver_offsets(const std::string& helper, std::chrono::milliseconds timeout, int cancel_fd);

} // namespace stuttometer::linux_port
