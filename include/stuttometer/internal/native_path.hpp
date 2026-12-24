#pragma once

#include <filesystem>
#include <string>

#include "stuttometer/privilege_utils.hpp"

namespace stuttometer {

// A path given on the command line. Linux file names are bytes, not necessarily UTF-8, so
// they must not pass through a wide string.
[[nodiscard]] inline std::filesystem::path native_path(const std::string& text) {
#if defined(_WIN32)
    return std::filesystem::path(utf8_to_utf16(text));
#else
    return std::filesystem::path(text);
#endif
}

// The path as text for a message.
[[nodiscard]] inline std::string path_text(const std::filesystem::path& path) {
#if defined(_WIN32)
    return utf16_to_utf8(path.native());
#else
    return path.native();
#endif
}

} // namespace stuttometer
