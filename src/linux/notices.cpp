#include "linux/notices.hpp"

namespace stuttometer::linux_port {

std::string_view disclaimer_text() noexcept {
    return "DISCLAIMER: Stuttometer is provided as is, without warranty of any kind. You are responsible for how you\n"
           "use it, with your own games and accounts. The authors are not liable for bans, suspended accounts, lost\n"
           "data or any other damage.\n";
}

std::string_view probe_notice_text() noexcept {
    return "To see frames, the capture writes one breakpoint byte into the graphics driver code\n"
           "mapped in the game, and removes it at the end. How anti-cheat systems react to this is not known.\n"
           "It refuses games in which it recognizes an anti-cheat, but it cannot recognize all of them: do not use it on\n"
           "a game with anti-cheat. For those there is --frame-source mangohud, which places no probe.\n";
}

std::string_view log_notice_text() noexcept {
    return "Frame source: the MangoHud log. No probe is placed and nothing is written to the game.\n"
           "MangoHud is itself a library loaded into the game. It is in common use, but no anti-cheat vendor guarantees\n"
           "anything about it. Shader compilation is not observed in this mode.\n";
}

std::string_view kernel_notice_text() noexcept {
    return "Frame source: the kernel. Nothing is placed in the game and no library is loaded into it.\n"
           "An anti-cheat may still notice that this program is running, and no vendor guarantees anything about it.\n"
           "This source is new: tried with the NVIDIA driver only. Shader compilation is not observed in this mode.\n";
}

} // namespace stuttometer::linux_port
