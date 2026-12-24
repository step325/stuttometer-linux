#pragma once

// A pseudo terminal for the output of the capture. Written to a pipe, the program's messages would
// stay in its buffer until 4 KiB are full: the window could not say that it waits for the game.

#include <QObject>
#include <QSocketNotifier>
#include <QStringDecoder>

#include <memory>

#include "linux/capture/unique_fd.hpp"

namespace stuttometer::launcher {

class OutputTerminal : public QObject {
    Q_OBJECT

public:
    explicit OutputTerminal(QObject* parent = nullptr);

    bool open();
    int child_end() const noexcept { return child_.get(); }  // for the child: its standard output and error
    void close_child_end();                                  // once the child has it
    void read_rest();                                        // after the child has ended

signals:
    void text_received(const QString& text);

private:
    bool read_some();  // false when there is nothing now

    linux_port::UniqueFd reader_;
    linux_port::UniqueFd child_;
    std::unique_ptr<QSocketNotifier> notifier_;
    QStringDecoder decoder_{QStringDecoder::Utf8};
};

} // namespace stuttometer::launcher
