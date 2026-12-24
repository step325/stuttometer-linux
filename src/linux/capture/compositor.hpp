#pragma once

#include <cstdint>

namespace stuttometer::linux_port {

// PID of the running Wayland compositor, which plays the role of dwm.exe; 0 when none is known.
uint32_t find_compositor_pid();

} // namespace stuttometer::linux_port
