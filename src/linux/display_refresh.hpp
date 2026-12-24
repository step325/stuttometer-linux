#pragma once

#include <array>
#include <cstddef>
#include <string>

namespace stuttometer::linux_impl {

// Refresh rates of the displays that are switched on.
struct ActiveDisplays {
    std::array<double, 16> hz{};
    size_t count{0};

    void add(double rate) noexcept {
        if (rate > 1.0 && count < hz.size()) hz[count++] = rate;
    }
    double fastest() const noexcept;
};

ActiveDisplays query_active_displays() noexcept;

// --refresh-hz: replaces what the displays say. 0 goes back to asking them.
void force_refresh_rate(double hz) noexcept;

// One line for the user: which rate is used and why. No compositor tells which display a game
// is on, so with several displays the choice can be wrong and must be visible.
std::string describe_refresh_choice(const ActiveDisplays& displays, double forced_hz);
std::string describe_refresh_choice();

} // namespace stuttometer::linux_impl
