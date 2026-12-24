// The MangoHud log (src/linux/mangohud): the game writes the file. The first byte is the size of the pieces in
// which the rest is appended while the reader follows it.
#include "fuzz_common.hpp"
#include "linux/mangohud/log_reader.hpp"
#include "stuttometer/privilege_utils.hpp"

#include <cmath>
#include <memory>

#include <sys/mman.h>
#include <unistd.h>

using namespace stuttometer::linux_port;

namespace {

constexpr uint32_t PID = 4242;

void check_event(void* count, const stt_event& event) noexcept {
    ++*static_cast<size_t*>(count);
    FUZZ_CHECK(event.kind == STT_KIND_PRESENT && event.pid == PID && event.tid == 0);
    FUZZ_CHECK(event.ts_ns <= stuttometer::get_current_qpc());  // no frame from the future
}

void check_lines(std::string_view text) {
    MangoHudParser parser;
    MangoHudRow row;
    while (!text.empty()) {
        const auto line = parser.parse(stt_fuzz::take_until(text, '\n'), row);
        FUZZ_CHECK(line != MangoHudParser::Line::ROW || (parser.has_header() && std::isfinite(row.frametime_ms)));
        FUZZ_CHECK(row.frametime_ms >= 0.0);
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size < 2) return 0;
    const size_t piece = (data[0] + 1U) * 16U;
    const std::string_view text = stt_fuzz::as_text(data + 1, size - 1);
    check_lines(text);

    const UniqueFd file(memfd_create("log", MFD_CLOEXEC));
    FUZZ_CHECK(static_cast<bool>(file));
    const auto reader = std::make_unique<MangoHudLogReader>();
    reader->follow(PID, UniqueFd(dup(file.get())));
    size_t events = 0;
    for (size_t at = 0; at < text.size(); at += piece) {
        const std::string_view part = text.substr(at, piece);
        FUZZ_CHECK(write(file.get(), part.data(), part.size()) == static_cast<ssize_t>(part.size()));
        reader->poll(check_event, &events);
    }
    FUZZ_CHECK(events <= text.size() / 4);
    reader->follow(PID, UniqueFd());
    reader->poll(check_event, &events);
    FUZZ_CHECK(reader->state() == LogState::NO_LOG);
    return 0;
}
