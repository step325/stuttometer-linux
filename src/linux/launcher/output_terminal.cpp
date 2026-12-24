#include "linux/launcher/output_terminal.hpp"

#include <cerrno>

#include <fcntl.h>
#include <pty.h>
#include <termios.h>
#include <unistd.h>

namespace stuttometer::launcher {

namespace {

constexpr int MAX_READS_AT_ONCE = 16;  // the window stays responsive however much arrives

} // namespace

OutputTerminal::OutputTerminal(QObject* parent) : QObject(parent) {}

bool OutputTerminal::open() {
    notifier_.reset();
    decoder_.resetState();
    int reader = -1, child = -1;
    termios settings{};
    cfmakeraw(&settings);  // no added carriage returns
    winsize size{.ws_row = 24, .ws_col = 200, .ws_xpixel = 0, .ws_ypixel = 0};
    if (openpty(&reader, &child, nullptr, &settings, &size) != 0) return false;
    reader_.reset(reader);
    child_.reset(child);
    for (const int fd : {reader, child}) fcntl(fd, F_SETFD, FD_CLOEXEC);
    fcntl(reader, F_SETFL, fcntl(reader, F_GETFL) | O_NONBLOCK);
    notifier_ = std::make_unique<QSocketNotifier>(reader, QSocketNotifier::Read);
    connect(notifier_.get(), &QSocketNotifier::activated, this, [this] {
        for (int i = 0; i < MAX_READS_AT_ONCE && read_some(); ++i) {}
    });
    return true;
}

void OutputTerminal::close_child_end() { child_.reset(); }

void OutputTerminal::read_rest() {
    constexpr int MAX_READS = 1024;  // a child of the program could still hold the terminal and write
    for (int i = 0; i < MAX_READS && read_some(); ++i) {}
    if (notifier_) notifier_->setEnabled(false);
}

bool OutputTerminal::read_some() {
    char buffer[4096];
    const ssize_t length = ::read(reader_.get(), buffer, sizeof buffer);
    if (length > 0) {
        const QString text = decoder_.decode(QByteArrayView(buffer, length));
        if (!text.isEmpty()) emit text_received(text);
        return true;
    }
    if (length < 0 && errno == EINTR) return true;
    // EIO: nobody has the other end any more. The notifier would fire without end.
    if (length == 0 || errno != EAGAIN) notifier_->setEnabled(false);
    return false;
}

} // namespace stuttometer::launcher
