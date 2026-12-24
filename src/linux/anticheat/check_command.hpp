#pragma once

// "--check-game DIR", "--check-pid PID" and "--disclaimer": answers for people and for a launcher.
// They need no root and load nothing into the kernel.

#include <optional>
#include <ostream>
#include <string>
#include <string_view>

#include "linux/anticheat/inspection.hpp"

namespace stuttometer::linux_port {

// One JSON object. "schema" changes only when a field changes its meaning or goes away.
std::string inspection_as_json(const GameInspection& inspection);

bool is_check_command(std::string_view argument) noexcept;

// Runs the command when the first argument is one of the three. A value is the exit code.
std::optional<int> run_check_command(int argc, const char* const* argv, std::ostream& out, std::ostream& err);

} // namespace stuttometer::linux_port
