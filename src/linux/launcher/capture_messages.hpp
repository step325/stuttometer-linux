#pragma once

// What the messages of the program say about the frames of the game. Without this, a capture that never
// saw the game would look like one without stutters.

#include <QString>

namespace stuttometer::launcher {

enum class FrameSight {
    WAITING,   // nothing yet: the game may not be running
    WATCHING,
    DOUBT,     // the program said that frames are missing, or that something failed
};

class CaptureMessages {
public:
    void clear();
    void add(const QString& text);  // in pieces of any size

    FrameSight sight() const noexcept { return sight_; }
    bool has_target_ended() const noexcept { return has_target_ended_; }  // and a new process will not be followed

private:
    void read_line(const QString& line);

    QString rest_;  // the beginning of a line
    FrameSight sight_{FrameSight::WAITING};
    bool has_target_ended_{false};
};

} // namespace stuttometer::launcher
