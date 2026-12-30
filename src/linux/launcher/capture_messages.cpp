#include "linux/launcher/capture_messages.hpp"

namespace stuttometer::launcher {

namespace {

constexpr qsizetype MAX_LINE = 4096;

} // namespace

void CaptureMessages::clear() { *this = {}; }

void CaptureMessages::add(const QString& text) {
    rest_ += text;
    qsizetype begin = 0;
    for (qsizetype end = rest_.indexOf('\n'); end >= 0; end = rest_.indexOf('\n', begin)) {
        read_line(rest_.mid(begin, end - begin));
        begin = end + 1;
    }
    rest_.remove(0, begin);
    if (rest_.size() > MAX_LINE) rest_.clear();
}

void CaptureMessages::read_line(const QString& line) {
    if (line.contains("[STUTTOMETER] Watching the frames of")) {
        sight_ = FrameSight::WATCHING;
        has_target_ended_ = false;
    } else if (line.contains("[STUTTOMETER] No frames seen from") || line.contains("error: [STUTTOMETER]")) {
        sight_ = FrameSight::DOUBT;
    } else if (line.contains("[STUTTOMETER] The target has ended")) {
        has_target_ended_ = true;
    }
}

} // namespace stuttometer::launcher
