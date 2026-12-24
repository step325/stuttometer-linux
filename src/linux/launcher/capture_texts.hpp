#pragma once

// What each state and each end of a capture means for the user.

#include "linux/launcher/capture_command.hpp"
#include "linux/launcher/capture_process.hpp"
#include "linux/launcher/strings.hpp"

namespace stuttometer::launcher {

struct CaptureText {
    const char* title;
    const char* detail;
};

CaptureText text_of(CaptureState state) noexcept;
CaptureText text_of(CaptureEnd end) noexcept;
const char* text_of(CommandRefusal refusal) noexcept;
// The capture was not started, and a terminal can do it as well.
bool can_use_terminal(CaptureEnd end) noexcept;

} // namespace stuttometer::launcher
