#include "linux/capture/process_maps.hpp"

#include <charconv>
#include <fstream>

namespace stuttometer::linux_port {

namespace {

constexpr size_t MAX_LINE_BYTES = 8192;
constexpr size_t MAX_LINES = 262'144;
constexpr std::string_view DELETED_SUFFIX = " (deleted)";

bool take_number(std::string_view& text, int base, char terminator, uint64_t& value) noexcept {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value, base);
    const auto used = static_cast<size_t>(result.ptr - text.data());
    if (result.ec != std::errc{} || used >= text.size() || text[used] != terminator) return false;
    text.remove_prefix(used + 1);
    return true;
}

bool skip_field(std::string_view& text) noexcept {
    const size_t space = text.find(' ');
    if (space == std::string_view::npos) return false;
    text.remove_prefix(space + 1);
    return true;
}

} // namespace

std::optional<FileMapping> parse_mapping(std::string_view line) {
    FileMapping mapping;
    if (!take_number(line, 16, '-', mapping.start) || !take_number(line, 16, ' ', mapping.end)) return std::nullopt;
    if (line.size() < 5 || line[2] != 'x' || line[4] != ' ' || mapping.end <= mapping.start) return std::nullopt;
    line.remove_prefix(5);
    if (!take_number(line, 16, ' ', mapping.file_offset) || !skip_field(line)) return std::nullopt;
    if (!take_number(line, 10, ' ', mapping.inode) || mapping.inode == 0) return std::nullopt;

    const size_t path = line.find_first_not_of(' ');
    if (path == std::string_view::npos || line[path] != '/') return std::nullopt;
    line.remove_prefix(path);
    if (line.ends_with(DELETED_SUFFIX)) {
        mapping.deleted = true;
        line.remove_suffix(DELETED_SUFFIX.size());
    }
    mapping.path = line;
    return mapping;
}

std::vector<FileMapping> parse_mappings(std::istream& maps) {
    std::vector<FileMapping> found;
    std::string line;
    for (size_t count = 0; count < MAX_LINES && std::getline(maps, line); ++count) {
        if (line.size() > MAX_LINE_BYTES) continue;
        if (auto mapping = parse_mapping(line)) found.push_back(std::move(*mapping));
    }
    return found;
}

std::vector<FileMapping> read_mappings(uint32_t pid) {
    std::ifstream maps("/proc/" + std::to_string(pid) + "/maps");
    return parse_mappings(maps);
}

} // namespace stuttometer::linux_port
