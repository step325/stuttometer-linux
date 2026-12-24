#include "linux/mangohud/log_parser.hpp"

#include <charconv>
#include <cmath>

namespace stuttometer::linux_port {

namespace {

constexpr size_t MAX_COLUMNS = 64;
constexpr size_t NO_COLUMN = MAX_COLUMNS;
constexpr uint64_t MAX_ELAPSED_NS = 90ULL * 24 * 3600 * 1'000'000'000;  // 90 days: more is not a game

// Calls handle(index, field) for each field.
template <typename Handle>
void for_each_field(std::string_view line, Handle&& handle) noexcept {
    for (size_t index = 0; index < MAX_COLUMNS; ++index) {
        const size_t comma = line.find(',');
        handle(index, line.substr(0, comma));
        if (comma == std::string_view::npos) return;
        line.remove_prefix(comma + 1);
    }
}

template <typename Number>
bool parse_whole(std::string_view text, Number& value) noexcept {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() && !text.empty();
}

} // namespace

bool MangoHudParser::parse_header(std::string_view line) noexcept {
    size_t fps = NO_COLUMN, frametime = NO_COLUMN, elapsed = NO_COLUMN;
    for_each_field(line, [&](size_t index, std::string_view name) noexcept {
        if (name == "fps") fps = index;
        if (name == "frametime") frametime = index;
        if (name == "elapsed") elapsed = index;
    });
    if (fps == NO_COLUMN || frametime == NO_COLUMN || elapsed == NO_COLUMN) return false;
    frametime_column_ = frametime;
    elapsed_column_ = elapsed;
    return has_header_ = true;
}

MangoHudParser::Line MangoHudParser::parse(std::string_view line, MangoHudRow& row) noexcept {
    if (line.empty() || line.size() > MAX_LINE_BYTES) return Line::OTHER;
    if (parse_header(line)) return Line::HEADER;
    if (!has_header_) return Line::OTHER;
    MangoHudRow parsed;
    bool has_frametime = false, has_elapsed = false;
    for_each_field(line, [&](size_t index, std::string_view field) noexcept {
        if (index == frametime_column_) has_frametime = parse_whole(field, parsed.frametime_ms);
        if (index == elapsed_column_) has_elapsed = parse_whole(field, parsed.elapsed_ns);
    });
    if (!has_frametime || !has_elapsed || parsed.elapsed_ns > MAX_ELAPSED_NS) return Line::OTHER;
    if (!std::isfinite(parsed.frametime_ms) || parsed.frametime_ms < 0.0) return Line::OTHER;
    row = parsed;
    return Line::ROW;
}

} // namespace stuttometer::linux_port
