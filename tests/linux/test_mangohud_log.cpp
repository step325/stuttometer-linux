// Frames from the log of MangoHud: lines, clock, following a file that grows, finding it.
// Nearest existing test: test_present_translator. It starts from events; here events are made from a file.
#include "translator_fixture.hpp"
#include "linux/mangohud/log_finder.hpp"
#include "linux/mangohud/log_reader.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace stt_test;
namespace fs = std::filesystem;

static fs::path g_dir;

// The clock of the reader. Only the test moves it, so a busy host changes nothing.
static uint64_t g_now = 100'000'000 * MS;
static uint64_t test_clock() { return g_now; }

// As written by MangoHud 0.8.4 on Linux.
static const std::string PREAMBLE =
    "os,cpu,gpu,ram,kernel,driver,cpuscheduler\n"
    "CachyOS,AMD Ryzen 7 7800X3D 8-Core Processor,NVIDIA GeForce RTX 4070,31925820,7.3.10-1-cachyos,,performance\n"
    "fps,frametime,cpu_load,cpu_power,gpu_load,cpu_temp,gpu_temp,gpu_core_clock,gpu_mem_clock,gpu_vram_used,gpu_power,"
    "ram_used,swap_used,process_rss,cpu_mhz,elapsed\n";

static std::string make_row(uint64_t elapsed_ns, double frametime_ms) {
    char text[256];
    std::snprintf(text, sizeof(text), "%g,%g,98.9117,0,0,74,43,600,3000,0.0195465,43,20.1479,24.0596,0,4811,%llu\n",
                  1000.0 / frametime_ms, frametime_ms, static_cast<unsigned long long>(elapsed_ns));
    return text;
}

static void test_lines() {
    using Line = MangoHudParser::Line;
    MangoHudParser parser;
    MangoHudRow row;
    STUTTO_ASSERT(parser.parse("60.0122,16.6633,1,2", row) == Line::OTHER);  // before the header
    STUTTO_ASSERT(parser.parse("os,cpu,gpu,ram,kernel,driver,cpuscheduler", row) == Line::OTHER);
    STUTTO_ASSERT(parser.parse("fps,frametime,cpu_load,elapsed", row) == Line::HEADER && parser.has_header());
    STUTTO_ASSERT(parser.parse("60.0122,16.6633,98.9,33035423", row) == Line::ROW);
    STUTTO_ASSERT(row.elapsed_ns == 33035423 && std::abs(row.frametime_ms - 16.6633) < 1e-9);
    STUTTO_ASSERT(parser.parse("0.8,1.23457e+06,98.9,33035424", row) == Line::ROW && row.frametime_ms == 1234570.0);
    for (const char* bad : {"", ",,,", "60,16.6,98.9", "60,16.6,98.9,", "60,nan,1,5", "60,inf,1,5", "60,-1,1,5", "60,1e999,1,5",
                            "60,16.6x,1,5", "60,16.6,1,-5", "60,16.6,1,5.5", "60,16.6,1,99999999999999999999",
                            "60,16.6,1,18446744073709551615", "fps,frametime"}) {
        STUTTO_ASSERT_MSG(parser.parse(bad, row) == Line::OTHER, bad);
    }
    // Other versions have other columns, in another order.
    STUTTO_ASSERT(parser.parse("fps,elapsed,frametime", row) == Line::HEADER);
    STUTTO_ASSERT(parser.parse("60,7,16", row) == Line::ROW && row.elapsed_ns == 7 && row.frametime_ms == 16.0);
}

struct LogFixture {
    explicit LogFixture(const std::string& name, const std::string& content = PREAMBLE)
        : path(g_dir / name), file(path, std::ios::binary | std::ios::app) {
        append(content);
        follow();
    }
    void append(const std::string& text) { file << text << std::flush; }
    void follow() { reader.follow(GAME, UniqueFd(open(path.c_str(), O_RDONLY | O_CLOEXEC))); }
    void poll() {
        reader.poll([](void* self, const stt_event& event) noexcept {
            static_cast<LogFixture*>(self)->events.push_back(event);
        }, this);
    }
    // Rows as a game writes them, each read a little later. Returns the clock of the last one.
    void play(int rows, uint64_t period_ns) {
        for (int i = 0; i < rows; ++i) {
            elapsed = g_now - start;
            append(make_row(elapsed, static_cast<double>(elapsed - previous) / 1e6));
            previous = elapsed;
            // Read 0.1 to 1 ms later, never at the same distance.
            const uint64_t delay_ns = (1 + static_cast<uint64_t>(i) * 7 % 10) * MS / 10;
            g_now += delay_ns;
            poll();
            g_now += period_ns - delay_ns;
        }
    }

    fs::path path;
    std::ofstream file;
    std::vector<stt_event> events;
    MangoHudLogReader reader{&test_clock};
    uint64_t start{g_now - MS};  // a row with the time 0 is none
    uint64_t previous{0};
    uint64_t elapsed{0};
};

static void test_following() {
    LogFixture log("follow.csv");
    log.poll();
    STUTTO_ASSERT(log.reader.state() == LogState::CALIBRATING);
    log.play(FrameClock::CALIBRATION_ROWS, 1 * MS);
    STUTTO_ASSERT(log.reader.state() == LogState::READING);
    const size_t begin = log.events.size();
    STUTTO_ASSERT(begin <= 1);  // nothing is emitted with a poor clock
    log.play(50, 2 * MS);
    STUTTO_ASSERT(log.events.size() == begin + 50);
    const stt_event& last = log.events.back();
    STUTTO_ASSERT(last.kind == STT_KIND_PRESENT && last.pid == GAME && last.tid == 0 && last.c == STT_API_VK_PRESENT);
    STUTTO_ASSERT(last.ts_ns >= log.start + log.elapsed);              // never before the frame
    STUTTO_ASSERT(last.ts_ns <= log.start + log.elapsed + MS / 10);    // the smallest delay

    // A row that arrives in two pieces, and one that never ends.
    log.elapsed = g_now - log.start;
    const std::string row = make_row(log.elapsed, static_cast<double>(log.elapsed - log.previous) / 1e6);
    log.append(row.substr(0, 20));
    log.poll();
    STUTTO_ASSERT(log.events.size() == begin + 50);
    log.append(row.substr(20));
    log.poll();
    STUTTO_ASSERT(log.events.size() == begin + 51);
    log.append(std::string(300'000, '7'));
    for (int i = 0; i < 10; ++i) log.poll();
    log.append("\n" + row);  // the same time again: not a frame
    log.append(make_row(g_now + 1000 * MS, 1.0));  // from the future: neither
    log.poll();
    STUTTO_ASSERT(log.events.size() == begin + 51 && log.reader.state() == LogState::READING);
    log.previous = log.elapsed;
    g_now += 2 * MS;
    log.play(1, 1 * MS);
    STUTTO_ASSERT(log.events.size() == begin + 52);

    log.reader.follow(GAME, UniqueFd());
    log.poll();
    STUTTO_ASSERT(log.reader.state() == LogState::NO_LOG);
}

// Attached in the middle of a game: the old rows say nothing about now, and must not become frames.
static void test_backlog_is_skipped() {
    std::string old = PREAMBLE;
    for (uint64_t i = 1; i <= 5000; ++i) old += make_row(i * 16 * MS, 16.0);
    LogFixture log("old.csv", old);
    log.poll();
    STUTTO_ASSERT(log.events.empty() && log.reader.state() == LogState::CALIBRATING);
    log.start = g_now - 5001 * 16 * MS;
    log.previous = 5000 * 16 * MS;
    log.play(FrameClock::CALIBRATION_ROWS + 10, 1 * MS);
    STUTTO_ASSERT(log.reader.state() == LogState::READING);
    STUTTO_ASSERT_MSG(log.events.size() >= 9 && log.events.size() <= 11, log.events.size());
    STUTTO_ASSERT(log.events.back().ts_ns >= log.start + log.elapsed && log.events.back().ts_ns < g_now);
}

static void test_unusable_logs() {
    LogFixture other("other.csv", std::string("time,score\n") + std::string(100'000, 'x'));
    for (int i = 0; i < 4; ++i) other.poll();
    STUTTO_ASSERT(other.reader.state() == LogState::INVALID && other.events.empty());

    // log_interval=100: a sample every 100 ms, each with the time of one frame.
    LogFixture sampled("sampled.csv");
    sampled.poll();
    for (uint64_t i = 1; i <= 2 * FrameClock::CALIBRATION_ROWS; ++i) {
        g_now += MS;
        sampled.append(make_row(i * MS, 0.1));
        sampled.poll();
    }
    STUTTO_ASSERT(sampled.reader.state() == LogState::NOT_PER_FRAME && sampled.events.empty());
}

static void test_a_stall_becomes_a_trigger() {
    Fixture f;
    LogFixture log("stall.csv");
    log.poll();
    const auto play = [&](int rows) {
        log.events.clear();
        log.play(rows, 4 * MS);
        for (const stt_event& event : log.events) f.frames.on_event(event);
    };
    play(250);
    g_now += 100 * MS;
    play(3);
    const auto seen = f.records(EventCategory::DXGI);
    STUTTO_ASSERT(seen.size() > 150 && seen.back().tid == 0 && seen.back().cpu_index == 255);
    TriggerInfo info;
    uint64_t from = 0, to = 0;
    STUTTO_ASSERT(f.engine.poll_state(g_now + 1000 * MS, info, from, to));
    STUTTO_ASSERT_MSG(info.duration_ms > 103.0 && info.duration_ms < 105.0, info.duration_ms);
    STUTTO_ASSERT(info.target_pid == GAME && info.target_tid == 0);
}

static void test_finding() {
    const auto self = static_cast<uint32_t>(getpid());
    STUTTO_ASSERT(!find_mangohud_log(self, {}).file);
    std::ofstream(g_dir / "game_summary.csv") << PREAMBLE;
    std::ofstream(g_dir / "scores.csv") << "a,b\n";
    std::ofstream(g_dir / "game_2026-12-24_13-50-56.csv") << PREAMBLE;
    const UniqueFd summary(open((g_dir / "game_summary.csv").c_str(), O_WRONLY | O_APPEND | O_CLOEXEC));
    const UniqueFd scores(open((g_dir / "scores.csv").c_str(), O_WRONLY | O_APPEND | O_CLOEXEC));
    STUTTO_ASSERT(!find_mangohud_log(self, {}).file);
    const UniqueFd log(open((g_dir / "game_2026-12-24_13-50-56.csv").c_str(), O_WRONLY | O_APPEND | O_CLOEXEC));
    const LogSearch first = find_mangohud_log(self, {});
    struct stat info {}, expected {};
    STUTTO_ASSERT(first.file && !first.is_current_open);
    STUTTO_ASSERT(fstat(first.file.get(), &info) == 0 && fstat(log.get(), &expected) == 0 && info.st_ino == expected.st_ino);
    const LogSearch again = find_mangohud_log(self, first.id);
    STUTTO_ASSERT(!again.file && again.is_current_open);
    STUTTO_ASSERT(!find_mangohud_log(0x7FFFFFFF, {}).file);
}

int main() {
    std::cout << "=== Stuttometer Linux MangoHud log tests ===\n";
    std::string dir = fs::temp_directory_path() / "stt_log_XXXXXX";
    if (mkdtemp(dir.data()) == nullptr) return 1;
    g_dir = dir;
    int code = 0;
    try {
        test_lines();
        test_following();
        test_backlog_is_skipped();
        test_unusable_logs();
        test_a_stall_becomes_a_trigger();
        test_finding();
        std::cout << "All tests PASSED.\n";
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        code = 1;
    }
    fs::remove_all(dir);
    return code;
}
