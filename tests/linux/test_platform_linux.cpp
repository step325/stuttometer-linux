#include "test_common.hpp"
#include "linux/display_refresh.hpp"
#include "linux/platform_internal.hpp"
#include "linux/win32_shims.hpp"
#include "stuttometer/privilege_utils.hpp"
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <thread>
#include <chrono>
#include <cerrno>
#include <cstring>
#include <pwd.h>

// Replaces the libc function: an account whose entry needs a large buffer (long GECOS field).
constexpr size_t PASSWD_ENTRY_BYTES = 100000;
extern "C" int getpwuid_r(uid_t uid, passwd* entry, char* buffer, size_t size, passwd** found) {
    *found = nullptr;
    if (size < PASSWD_ENTRY_BYTES) return ERANGE;
    std::strcpy(buffer, "big_account");
    *entry = passwd{};
    entry->pw_name = buffer;
    entry->pw_uid = uid;
    *found = entry;
    return 0;
}

namespace li = stuttometer::linux_impl;

static void test_capabilities_and_kernel_release() {
    auto caps = [](const char* text) {
        std::istringstream in(text);
        return li::has_tracing_capabilities(in);
    };
    STUTTO_ASSERT(caps("Name:\tx\nCapEff:\t000001ffffffffff\n"));
    STUTTO_ASSERT(caps("CapEff:\t000000c000000000\n"));   // CAP_PERFMON (38) | CAP_BPF (39)
    STUTTO_ASSERT(!caps("CapEff:\t0000004000000000\n"));  // CAP_PERFMON only
    STUTTO_ASSERT(!caps("CapEff:\t0000008000000000\n"));  // CAP_BPF only
    STUTTO_ASSERT(!caps("CapEff:\t0000000000000000\n"));
    STUTTO_ASSERT(!caps("CapEff:\tzz\n"));
    STUTTO_ASSERT(!caps(""));

    STUTTO_ASSERT(li::is_supported_kernel_release("6.6.0"));  // first with uprobe.multi
    STUTTO_ASSERT(li::is_supported_kernel_release("6.12.1-arch1-1"));
    STUTTO_ASSERT(li::is_supported_kernel_release("7.3.10-1-cachyos"));
    STUTTO_ASSERT(!li::is_supported_kernel_release("6.5.13"));
    STUTTO_ASSERT(!li::is_supported_kernel_release("5.8.0"));
    STUTTO_ASSERT(!li::is_supported_kernel_release("4.18.0-553.el8"));

    // Kernels whose uprobe.multi observes only the main thread: fixed in 6.6.35 and 6.9.5.
    for (const char* release : {"6.6.0-060600-generic", "6.6.34", "6.7.12", "6.8.0-90-generic", "6.9-rc3", "6.9.4-arch1-1"}) {
        STUTTO_ASSERT_MSG(li::may_miss_threads(release), release);
    }
    for (const char* release : {"6.6.35", "6.6.166-0606166-generic", "6.9.5", "6.10", "6.12.1-arch1-1", "7.6.0", "5.8.0", "", "6", "x"}) {
        STUTTO_ASSERT_MSG(!li::may_miss_threads(release), release);
    }
    STUTTO_ASSERT(!li::kernel_release().empty());

    STUTTO_ASSERT(stuttometer::get_os_build_string().rfind("Linux ", 0) == 0);
    STUTTO_ASSERT(stuttometer::is_supported_windows_build());
    STUTTO_ASSERT(stuttometer::enable_system_profile_privilege() == stuttometer::is_running_as_admin());

    // With the BPF programs loaded before the privilege drop, no capability is needed.
    const bool before = stuttometer::is_running_as_admin();
    li::set_tracing_ready(true);
    STUTTO_ASSERT(stuttometer::is_running_as_admin());
    li::set_tracing_ready(false);
    STUTTO_ASSERT(stuttometer::is_running_as_admin() == before);
}

static void test_clock() {
    STUTTO_ASSERT(stuttometer::get_qpc_frequency() == 1000000000ULL);
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const uint64_t reference = static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL + static_cast<uint64_t>(ts.tv_nsec);
    const uint64_t qpc = stuttometer::get_current_qpc();
    STUTTO_ASSERT(qpc >= reference && qpc - reference < 1000000000ULL);

    const uint64_t tick = GetTickCount64();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    STUTTO_ASSERT(GetTickCount64() - tick >= 19);

    const std::time_t epoch = 86400;
    std::tm utc{};
    STUTTO_ASSERT(gmtime_s(&utc, &epoch) == 0);
    STUTTO_ASSERT(utc.tm_year == 70 && utc.tm_mday == 2 && utc.tm_hour == 0);
}

static void test_encoding() {
    const std::string utf8 = "A \xc3\xa8 \xe6\x97\xa5 \xf0\x9f\x8e\xae";
    const std::wstring wide = L"A \u00e8 \u65e5 \U0001F3AE";
    STUTTO_ASSERT(stuttometer::utf8_to_utf16(utf8) == wide);
    STUTTO_ASSERT(stuttometer::utf16_to_utf8(wide) == utf8);
    STUTTO_ASSERT(stuttometer::utf8_to_utf16("").empty());
    STUTTO_ASSERT(stuttometer::utf16_to_utf8(L"").empty());

    const std::string bad = "\xEF\xBF\xBD";
    STUTTO_ASSERT(li::sanitize_utf8("ok\xff") == "ok" + bad);
    STUTTO_ASSERT(li::sanitize_utf8("\xc0\xaf") == bad + bad);             // overlong
    STUTTO_ASSERT(li::sanitize_utf8("\xed\xa0\x80") == bad + bad + bad);   // surrogate
    STUTTO_ASSERT(li::sanitize_utf8("\xf4\x90\x80\x80").size() == 4 * bad.size());  // above U+10FFFF
    STUTTO_ASSERT(li::sanitize_utf8("x\xe6\x97") == "x" + bad + bad);      // truncated tail
    STUTTO_ASSERT(li::sanitize_utf8(utf8) == utf8);
    STUTTO_ASSERT(stuttometer::utf8_to_utf16("\x80") == std::wstring(1, L'\uFFFD'));

    const wchar_t invalid[] = {static_cast<wchar_t>(0xD800), static_cast<wchar_t>(0x110000),
                               static_cast<wchar_t>(-1)};
    STUTTO_ASSERT(stuttometer::utf16_to_utf8(std::wstring_view(invalid, 3)) == bad + bad + bad);
}

static void test_refresh_choice() {
    namespace li = stuttometer::linux_impl;
    li::ActiveDisplays displays;
    STUTTO_ASSERT(li::describe_refresh_choice(displays, 0.0).find("60.00 Hz assumed") != std::string::npos);
    displays.add(59.997);
    displays.add(0.0);  // switched off
    STUTTO_ASSERT(displays.count == 1);
    STUTTO_ASSERT(li::describe_refresh_choice(displays, 0.0) ==
                  "Display refresh: 60.00 Hz, from the only active display.");
    displays.add(143.996);
    STUTTO_ASSERT(displays.fastest() == 143.996);
    const std::string choice = li::describe_refresh_choice(displays, 0.0);
    STUTTO_ASSERT_MSG(choice.find("144.00 Hz, the fastest of 2 active displays (60.00, 144.00 Hz)") != std::string::npos, choice);
    STUTTO_ASSERT(choice.find("--refresh-hz") != std::string::npos);
    STUTTO_ASSERT(li::describe_refresh_choice(displays, 60.0) == "Display refresh: 60.00 Hz, as set with --refresh-hz.");

    li::force_refresh_rate(75.0);
    const auto info = stuttometer::query_display_refresh_info(1234);
    li::force_refresh_rate(0.0);
    STUTTO_ASSERT(info.query_succeeded && info.refresh_rate_hz == 75.0);
    STUTTO_ASSERT(std::abs(info.vblank_interval_ms - 1000.0 / 75.0) < 1e-9);
}

static void test_username_and_display() {
    setenv("SUDO_USER", "stutto_invoker", 1);
    STUTTO_ASSERT(stuttometer::get_current_username() == "stutto_invoker");
    unsetenv("SUDO_USER");
    STUTTO_ASSERT(stuttometer::get_current_username() == "big_account");

    const auto info = stuttometer::query_display_refresh_info();
    STUTTO_ASSERT(info.refresh_rate_hz > 1.0 && info.refresh_rate_hz < 1000.0);
    const double expected_ms = info.query_succeeded ? 1000.0 / info.refresh_rate_hz
                                                    : stuttometer::DEFAULT_60HZ_VBLANK_MS;
    STUTTO_ASSERT(info.vblank_interval_ms == expected_ms);
    if (!info.query_succeeded) STUTTO_ASSERT(info.refresh_rate_hz == 60.0);
    std::cout << "  -> display: " << info.refresh_rate_hz << " Hz, query_succeeded="
              << info.query_succeeded << "\n";
}

int main() {
    std::cout << "=== Stuttometer Linux platform tests ===\n";
    try {
        test_capabilities_and_kernel_release();
        test_clock();
        test_encoding();
        test_refresh_choice();
        test_username_and_display();
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        return 1;
    }
    std::cout << "All tests PASSED.\n";
    return 0;
}
