#pragma once

// Executable file mappings of a process, from /proc/<pid>/maps.

#include <cstdint>
#include <istream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace stuttometer::linux_port {

struct FileMapping {
    uint64_t start{0};
    uint64_t end{0};
    uint64_t file_offset{0};
    uint64_t inode{0};
    std::string path;     // as seen by the process: open it below /proc/<pid>/root
    bool deleted{false};  // the file was replaced on disk after it was mapped
};

// Executable, file-backed mappings only; nullopt for anything else or malformed input.
std::optional<FileMapping> parse_mapping(std::string_view line);

// Bounded: overlong lines are skipped and the number of lines is limited.
std::vector<FileMapping> parse_mappings(std::istream& maps);

std::vector<FileMapping> read_mappings(uint32_t pid);

} // namespace stuttometer::linux_port
