// Writes the seed inputs of fuzz_events. Generated at build time from the real struct, so they
// stay valid when the event layout changes. Usage: make_event_seeds <directory>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <linux/types.h>

#include "stt_abi.h"

namespace {

constexpr uint8_t PLAIN = 0;
constexpr uint8_t DRAIN = 8;  // see Control in fuzz_events.cpp

stt_event make_event(uint16_t kind, uint64_t ts_ns, uint64_t dur_ns) {
    stt_event event{};
    event.kind = kind;
    event.ts_ns = ts_ns;
    event.dur_ns = dur_ns;
    event.pid = 1;
    event.tid = 2;
    std::memcpy(event.name, "game", 4);
    return event;
}

void append(std::string& out, uint8_t control, const stt_event& event) {
    out.push_back(static_cast<char>(control));
    out.append(reinterpret_cast<const char*>(&event), sizeof(event));
}

// A steady stream of presents with one late frame.
std::string frames_seed() {
    std::string out(1, '\1');
    uint64_t now_ns = 1'000'000'000;
    for (int i = 0; i < 12; ++i) {
        now_ns += i == 10 ? 90'000'000 : 16'000'000;
        stt_event event = make_event(STT_KIND_PRESENT, now_ns, 1'000'000);
        event.a = 0x10;
        event.c = STT_API_VK_PRESENT;
        append(out, PLAIN, event);
    }
    return out;
}

// One event of every kind; the second one of a kind continues its episode.
std::string kinds_seed() {
    std::string out(1, '\2');
    uint64_t now_ns = 1'000'000'000;
    for (uint16_t kind = STT_KIND_PRESENT; kind <= STT_KIND_COMPACT; ++kind) {
        for (int i = 0; i < 2; ++i) {
            now_ns += 1'500'000;
            stt_event event = make_event(kind, now_ns, 1'200'000);
            event.a = 3'000'000;
            event.b = 400'000;
            event.c = 1;
            event.flags = STT_F_VOLUNTARY | STT_F_IOWAIT;
            append(out, i == 0 ? PLAIN : DRAIN, event);
        }
    }
    return out;
}

bool write(const std::filesystem::path& path, const std::string& bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return file.good();
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::filesystem::path dir = argv[1];
    std::filesystem::create_directories(dir);
    return write(dir / "frames", frames_seed()) && write(dir / "kinds", kinds_seed()) ? 0 : 1;
}
