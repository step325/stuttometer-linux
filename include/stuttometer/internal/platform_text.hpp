#pragma once

#include <string_view>

namespace stuttometer {

// Text for the user. The sources keep the Windows sentence; on Linux it is the key of a
// translation, and a sentence without one is shown unchanged.
#if defined(_WIN32)
[[nodiscard]] constexpr std::string_view platform_text(std::string_view text) noexcept { return text; }
#else
[[nodiscard]] std::string_view platform_text(std::string_view text) noexcept;
#endif

} // namespace stuttometer
