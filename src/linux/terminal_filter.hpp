#pragma once

#include <cstdint>
#include <mutex>
#include <ostream>
#include <streambuf>
#include <string>
#include <string_view>

namespace stuttometer::linux_port {

// Replaces control characters, except newline and tab, with '?'. Messages repeat text that
// others wrote (config files, process names); an escape sequence in it could drive the terminal.
std::string without_control_characters(std::string_view text);

// From now on error messages lose paths and user names, as reports do with --redact.
void redact_error_messages(bool enabled) noexcept;
bool has_redact_option(int argc, const char* const* argv) noexcept;

enum class TerminalContent : uint8_t { REPORTS, ERRORS };  // reports are redacted where they are made

// While alive, everything written to the stream passes through the functions above.
class TerminalFilter : private std::streambuf {
public:
    TerminalFilter(std::ostream& stream, TerminalContent content)
        : content_(content), stream_(stream), target_(stream.rdbuf(this)) {}
    ~TerminalFilter() override;
    TerminalFilter(const TerminalFilter&) = delete;
    TerminalFilter& operator=(const TerminalFilter&) = delete;

private:
    int overflow(int c) override;
    std::streamsize xsputn(const char* text, std::streamsize size) override;
    int sync() override { return target_->pubsync(); }
    void write_redacted(std::string_view text);

    const TerminalContent content_;
    std::ostream& stream_;
    std::streambuf* target_;
    // Only for redaction, which needs whole lines: a message arrives in pieces.
    std::mutex mutex_;
    std::string line_;
};

} // namespace stuttometer::linux_port
