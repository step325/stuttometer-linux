#pragma once

// Lines of a MangoHud log (CSV). The file is written inside the game: nothing in it is trusted.
// No allocation, no exceptions: the frames consumer calls this.

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace stuttometer::linux_port {

struct MangoHudRow {
    uint64_t elapsed_ns{0};    // since the log was started, on the monotonic clock of the game
    double frametime_ms{0.0};  // since the present before
};

class MangoHudParser {
public:
    enum class Line : uint8_t { OTHER, HEADER, ROW };

    static constexpr size_t MAX_LINE_BYTES = 1024;  // about 110 in practice; the line with the hardware is longer

    // Columns are found by name, since they change between versions of MangoHud. Rows before the
    // header are OTHER, and so is anything malformed after it.
    Line parse(std::string_view line, MangoHudRow& row) noexcept;
    bool has_header() const noexcept { return has_header_; }

private:
    bool parse_header(std::string_view line) noexcept;

    size_t frametime_column_{0};
    size_t elapsed_column_{0};
    bool has_header_{false};
};

} // namespace stuttometer::linux_port
