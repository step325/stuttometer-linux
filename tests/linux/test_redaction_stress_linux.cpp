// Property and timing checks for --redact. Separate from test_redaction_linux to keep
// each file small.
#include "test_common.hpp"
#include "stuttometer/internal/redaction_utils.hpp"
#include <chrono>
#include <random>

static bool name_byte(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-' || c == '$';
}

// True when user appears right after a separator and is a whole component.
static bool leaks_component(const std::string& out, const std::string& user) {
    for (size_t at = out.find(user); at != std::string::npos; at = out.find(user, at + 1)) {
        if (at == 0 || (out[at - 1] != '/' && out[at - 1] != '\\')) continue;
        const size_t end = at + user.size();
        if (end == out.size()) return true;
        const bool extension = out[end] == '.' && end + 1 < out.size() && name_byte(out[end + 1]);
        if (!name_byte(out[end]) && !extension) return true;
    }
    return false;
}

static size_t count_of(const std::string& text, std::string_view needle) {
    size_t total = 0;
    for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1)) ++total;
    return total;
}

static void test_random_strings_never_leak_the_user() {
    std::mt19937 rng(20261223);
    for (const std::string user : {"bob", "alice"}) {
        const std::vector<std::string> pieces = {
            "/home/", "/run/media/", "/root/", "/proc/1/root/", "/games/", "steamapps/", "compatdata/",
            "Z:\\", "C:/", "\\\\", "//", "~/", "file://", "https://", user, user + "/", "/" + user, "\\" + user,
            "/usr/lib/", "/etc/", "/proc/1/cwd/", "../", "./", "~" + user, "=", "\xc3\xa9", "\xe2\x80\xa6",
            "x", "My Games", " ", "/", "\\", ".", ":", "\n", "\r", "\t", "\"", "'", "`", ",", ";",
            "(", ")", "[", "]", "{", "}", "<", ">", "~"};
        for (int round = 0; round < 5000; ++round) {
            std::string in;
            for (int n = static_cast<int>(rng() % 14); n > 0; --n) {
                if (rng() % 8 == 0) in.push_back(static_cast<char>(rng() % 256));
                else in += pieces[rng() % pieces.size()];
            }
            const std::string out = stuttometer::redact_paths_and_usernames_in_text_with_user(in, user);
            // The internal "C:" marker must never survive into the output.
            STUTTO_ASSERT(count_of(out, "C:") <= count_of(in, "C:"));
            if (leaks_component(out, user)) {
                std::cerr << "user=" << user << "\nInput:  " << in << "\nOutput: " << out << "\n";
                STUTTO_ASSERT(!leaks_component(out, user));
            }
        }
    }
}

// Default is to redact: a component below a non-system root never comes out.
static void test_random_paths_never_leak_a_component() {
    std::mt19937 rng(20261224);
    const std::vector<std::string> before = {"", "a ", "=", "(", "\"", "'", "`", "x:", "/usr/lib/a ", "/usr/bin:",
                                             "/games/y ", "/etc/a b:", "\n", "...", "https://example.org/a "};
    const std::vector<std::string> roots = {"/games/", "/nix/store/", "/home/", "/My Disk/", "/usr/local/", "../", "./",
                                            "~/", "~bob/", "/proc/7/cwd/", "/usr/lib/../", "/dev/shm/", "//nas/"};
    const std::vector<std::string> middle = {"a/", "My Games/", "G (x86)/", "v1.2 beta/", "\xff/", "../", "x:y/", "-/"};
    const std::vector<std::string> after = {"", " /usr/lib/b", ":/usr/lib/b", " and /etc/c d", " https://a.b/c", ", x"};
    const auto pick = [&](const std::vector<std::string>& from) { return from[rng() % from.size()]; };
    for (int round = 0; round < 10000; ++round) {
        std::string in = pick(before) + pick(roots);
        for (size_t n = rng() % 3; n > 0; --n) in += pick(middle);
        in += "s3cret one" + pick(after);
        const std::string out = stuttometer::redact_paths_and_usernames_in_text_with_user(in, "alice");
        const bool leaked = out.find("s3cret") != std::string::npos || out.find("one") != std::string::npos;
        if (leaked) std::cerr << "Input:  " << in << "\nOutput: " << out << "\n";
        STUTTO_ASSERT(!leaked);
    }
}

static double milliseconds_for(const std::string& unit, size_t bytes) {
    std::string in;
    while (in.size() < bytes) in += unit;
    const auto start = std::chrono::steady_clock::now();
    const std::string out = stuttometer::redact_paths_and_usernames_in_text_with_user(in, "bob");
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

static void test_one_megabyte_is_linear() {
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    constexpr size_t BYTES = 256 * 1024;  // sanitizers are about 10 times slower
#else
    constexpr size_t BYTES = 1024 * 1024;
#endif
    for (const char* unit : {"plain words with no path at all ", "/", " /", " /a", "a/", "\"/", "'/tmp/a ",
                             "/home/bob/x, ", "/home/bob/x ", "(/x", "~/", "/x/bob ", " /steamapps", "/x/bob, ",
                             "/x/y", " /x/y", "=/x/y", "(/x/y", ":/x/y", "-/x/y",
                             "\\/x", "\\", ".", "./", "../", ". ", "~a",
                             "/x y ", "(/x y", "/usr/lib/x", " /usr/lib/x", "=/usr/lib/x", "(/usr/lib/x", "/usr/lib/x ",
                             "/usr/lib/../", "/etc ", "https://a/-/b", "https://", "\xe2\x80\xa6/x/y", "\x80/x/y",
                             "'/x/y", "/x/y'z", "/x/y /usr/lib/z ", "[/x/y ", ".\\", "../\\", "/x/y=/usr/lib/z"}) {
        const double full = milliseconds_for(unit, BYTES);
        std::cout << "  -> " << BYTES / 1024 << " KB of \"" << unit << "\": " << full << " ms\n";
        STUTTO_ASSERT(full < 3000.0);  // quadratic behaviour would take minutes
    }
}

int main() {
    std::cout << "=== Stuttometer Linux redaction stress tests ===\n";
    try {
        test_random_strings_never_leak_the_user();
        test_random_paths_never_leak_a_component();
        test_one_megabyte_is_linear();
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        return 1;
    }
    std::cout << "All tests PASSED.\n";
    return 0;
}
