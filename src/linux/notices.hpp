#pragma once

// Texts about risk and responsibility. One source for the start of a capture, the options that
// print them and any program that shows them, such as a launcher.

#include <string_view>

namespace stuttometer::linux_port {

// Exit codes of a capture and of --check-game and --check-pid. 0 to 3 are those of every platform.
inline constexpr int EXIT_ANTI_CHEAT = 4;    // an anti-cheat was recognized: no probe was placed, or all were removed
inline constexpr int EXIT_UNDETERMINED = 5;  // the check could not be completed: treated the same way

std::string_view disclaimer_text() noexcept;     // who answers for what
std::string_view probe_notice_text() noexcept;   // what a capture with probes does to the game
std::string_view log_notice_text() noexcept;     // what a capture from the MangoHud log does and does not do
std::string_view kernel_notice_text() noexcept;  // what a capture from the kernel does and does not do

} // namespace stuttometer::linux_port
