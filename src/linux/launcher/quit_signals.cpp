#include "linux/launcher/quit_signals.hpp"

#include <cerrno>
#include <csignal>
#include <cstdint>

#include <QSocketNotifier>

#include <sys/eventfd.h>
#include <unistd.h>

namespace stuttometer::launcher {

namespace {

constexpr int SIGNALS[] = {SIGINT, SIGTERM, SIGHUP};
volatile std::sig_atomic_t g_event = -1;

extern "C" void remember_signal(int) {
    const int saved = errno;
    const uint64_t one = 1;
    [[maybe_unused]] const ssize_t written = ::write(g_event, &one, sizeof one);
    errno = saved;
}

void set_handler(void (*handler)(int)) {
    struct sigaction action {};
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    action.sa_handler = handler;
    for (const int number : SIGNALS) sigaction(number, &action, nullptr);
}

} // namespace

QuitSignals::QuitSignals(QObject* parent, std::function<void()> quit) : QObject(parent) {
    g_event = ::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (g_event < 0) return;
    auto* notifier = new QSocketNotifier(g_event, QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, [quit = std::move(quit)] {
        uint64_t count = 0;
        if (::read(g_event, &count, sizeof count) > 0) quit();
    });
    set_handler(remember_signal);
}

QuitSignals::~QuitSignals() {
    set_handler(SIG_DFL);
    if (g_event >= 0) ::close(g_event);
    g_event = -1;
}

} // namespace stuttometer::launcher
