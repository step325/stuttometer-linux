#pragma once

// The console control API used by main.cpp, on top of POSIX signals.

#include <atomic>
#include <csignal>
#include <cstdint>

using BOOL = int;
using DWORD = uint32_t;
#define WINAPI
inline constexpr BOOL TRUE = 1;
inline constexpr BOOL FALSE = 0;
inline constexpr DWORD CTRL_C_EVENT = 0;
inline constexpr DWORD CTRL_BREAK_EVENT = 1;
inline constexpr DWORD CTRL_CLOSE_EVENT = 2;
inline constexpr DWORD CTRL_LOGOFF_EVENT = 5;
inline constexpr DWORD CTRL_SHUTDOWN_EVENT = 6;

using ConsoleCtrlHandler = BOOL (*)(DWORD);

namespace stuttometer::linux_port::detail {

inline std::atomic<ConsoleCtrlHandler> g_ctrl_handler{nullptr};
static_assert(std::atomic<ConsoleCtrlHandler>::is_always_lock_free, "read inside a signal handler");

extern "C" inline void forward_signal(int signal_number) {
    // The handler only stores to an atomic flag, which is safe here.
    if (const ConsoleCtrlHandler handler = g_ctrl_handler.load(std::memory_order_acquire)) {
        handler(signal_number == SIGINT ? CTRL_C_EVENT : CTRL_BREAK_EVENT);
    }
}

} // namespace stuttometer::linux_port::detail

// SIGINT, SIGTERM and SIGHUP all stop the capture cleanly. SIGPIPE is ignored while a handler
// is installed, so that a closed --dump-events pipe becomes a counted write error.
inline BOOL SetConsoleCtrlHandler(ConsoleCtrlHandler handler, BOOL add) noexcept {
    namespace detail = stuttometer::linux_port::detail;
    detail::g_ctrl_handler.store(add != FALSE ? handler : nullptr, std::memory_order_release);
    struct sigaction action {};
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    action.sa_handler = add != FALSE ? detail::forward_signal : SIG_DFL;
    bool installed = true;
    for (const int signal_number : {SIGINT, SIGTERM, SIGHUP}) {
        installed = sigaction(signal_number, &action, nullptr) == 0 && installed;
    }
    action.sa_handler = add != FALSE ? SIG_IGN : SIG_DFL;
    return sigaction(SIGPIPE, &action, nullptr) == 0 && installed ? TRUE : FALSE;
}
