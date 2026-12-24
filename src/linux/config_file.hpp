#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace stuttometer::linux_port {

// Content of a --config file. Only regular files up to 1 MiB: a FIFO or a device would block
// or never end. On failure error says why.
std::optional<std::string> read_config_file(const std::filesystem::path& path, std::string& error);

} // namespace stuttometer::linux_port
