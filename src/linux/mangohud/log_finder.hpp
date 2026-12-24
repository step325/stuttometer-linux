#pragma once

// Finds the log that MangoHud keeps open inside a process. The list of open files of the process is
// read from /proc, as "ls -l /proc/PID/fd" does: exact, where a file name and a date would be a guess.

#include <cstdint>
#include <string>
#include <utility>

#include "linux/capture/unique_fd.hpp"

namespace stuttometer::linux_port {

using LogId = std::pair<uint64_t, uint64_t>;  // device, inode

struct LogSearch {
    bool is_current_open{false};  // the process still writes to the file that is already followed
    UniqueFd file;                // another log, opened for reading; empty when there is none
    LogId id{};
};

LogSearch find_mangohud_log(uint32_t pid, const LogId& current, const std::string& proc_root = "/proc");

} // namespace stuttometer::linux_port
