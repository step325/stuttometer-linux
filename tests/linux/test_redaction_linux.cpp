// Nearest existing test: test_json_schema (redaction cases through JsonReporter).
// Those assert Windows inputs on every platform; adding POSIX-only cases there would
// mean platform guards inside a large upstream test.
#include "test_common.hpp"
#include "stuttometer/internal/redaction_utils.hpp"

static std::string redact(std::string_view in, std::string_view user = "alice") {
    return stuttometer::redact_paths_and_usernames_in_text_with_user(in, user);
}

// Mismatches are counted, not thrown, so that one run lists all of them.
static int g_mismatches = 0;

static void expect(std::string_view in, std::string_view expected, std::string_view user = "alice") {
    const std::string out = redact(in, user);
    if (out != expected) {
        ++g_mismatches;
        std::cerr << "Input:    " << in << "\nExpected: " << expected << "\nActual:   " << out << "\n";
    }
}

static void test_prefixes() {
    for (const char* path : {
             "/home/alice/Games/x.pak", "/home/other/x", "/run/media/alice/Disk 1/x", "/run/user/1000/bus",
             "/var/home/alice/x", "/root/x.log", "/tmp/a", "/mnt/games/x", "/media/usb/x", "/opt/g/x",
             "/usr/local/x", "/srv/x", "/data/x", "/proc/4242/root/home/alice/x", "~/.local/share/Steam/x",
             "/home/alice/.steam/steamapps/compatdata/730/pfx/drive_c/users/steamuser/AppData/x",
             "/games/SteamLibrary/steamapps/common/G/g.exe", "/games/compatdata/7/pfx/drive_c/users/steamuser/x",
             "/games/alice/save.dat", ".../steamapps/compatdata/1/pfx", "file:///home/alice/x",
             "Z:\\home\\alice\\x", "Z:/home/alice/x", "C:\\users\\steamuser\\x", "D:/data/x",
             "\\\\?\\unix\\home\\alice\\x"}) {
        const std::string out = redact("Load " + std::string(path));
        const bool scheme = std::string_view(path).rfind("file:", 0) == 0;
        const bool dots = std::string_view(path).rfind("...", 0) == 0;
        expect("Load " + std::string(path),
               scheme ? "Load file:[PATH_REDACTED]" : (dots ? "Load ...[PATH_REDACTED]" : "Load [PATH_REDACTED]"));
    }
}

static void test_quotes_and_delimiters() {
    expect("Open \"/home/alice/My Games/a b.pak\" failed", "Open \"[PATH_REDACTED]\" failed");
    expect("Open '/home/alice/a, b].pak' failed", "Open '[PATH_REDACTED]' failed");
    expect("Open `/home/alice/x` failed", "Open `[PATH_REDACTED]` failed");
    expect("Open /home/alice/My Games/a b.pak", "Open [PATH_REDACTED]");
    expect("Open /home/alice/bob's stuff/x", "Open [PATH_REDACTED]");
    expect("Open /opt/Game (x86)/g [1]/x", "Open [PATH_REDACTED]");
    for (const char* tail : {"\nnext", "\rnext", "\tnext", "\" next", "' - next", "` next", ", next",
                             "; next", "] next", "} next", "> next", "< next", ") next", ". "}) {
        expect("at /home/alice/dir/file" + std::string(tail), "at [PATH_REDACTED]" + std::string(tail));
    }
    expect("{\"summary\":\"Stall in /home/alice/g/x.so\",\"pid\":1}",
           "{\"summary\":\"Stall in [PATH_REDACTED]\",\"pid\":1}");
    expect("{\"p\":\"\\/home\\/alice\\/x\"}", "{\"p\":\"\\[PATH_REDACTED]\"}");
    expect("PATH=/usr/bin:/home/alice/bin;", "PATH=/usr/bin:[PATH_REDACTED];");
}

static void test_measured_gaps() {
    expect("/games/library/save.dat took 30 ms", "[PATH_REDACTED]");
    expect("/nix/store/abc-foo/bin/foo", "[PATH_REDACTED]");
    expect("/etc/hostname", "/etc/hostname");  // a file name, not its content
    expect("../porto-medic/secret/file.txt", "[PATH_REDACTED]");
    // Declared limit: a bare relative path has the shape of "softirq/NET_RX".
    expect("Projects/porto-medic/target/x.rlib", "Projects/porto-medic/target/x.rlib");
    expect("/usr/lib/libvulkan.so.1 /usr/lib/libnvidia-glcore.so.570.1",
           "/usr/lib/libvulkan.so.1 /usr/lib/libnvidia-glcore.so.570.1");
    // Declared limit: "x.pak and module nvidia.ko" is a valid file name.
    expect("/mnt/SSD/Giochi/x.pak and module nvidia.ko", "[PATH_REDACTED]");
}

static void test_unknown_roots_are_redacted() {
    for (const char* path : {
             "/games/x", "/libri/anna/x", "/library/x", "/etc-old/x", "/Home/x", "/sbin/x", "//games/x", "/games//x",
             "/My Games/x", "/Game (x86)/x", "/games[1]/x", "/Anna's Games/x", "/My\\ Games/x", "/a.b/c", "/\xc3\xa9/x",
             "/usr", "/usr/./lib/x", "~anna/notes", "~_x-1/notes", "\\\\?\\unix/x/y"}) {
        for (const char* before : {"Load ", "", "(", "path=", "aa:", "x|", "\xe2\x80\x9c", "\xe2\x86\x92"}) {
            expect(std::string(before) + path, std::string(before) + "[PATH_REDACTED]");
        }
    }
    expect("{\"p\":\"\\/games\\/library\\/x\"}", "{\"p\":\"\\[PATH_REDACTED]\"}");
    expect("smb://nas/anna/x", "smb:[PATH_REDACTED]");
    expect("file:///games/x", "file:[PATH_REDACTED]");
    expect(".../common/Game/x", "...[PATH_REDACTED]");
    expect("Load /games/\xff\xfe/\x80x", "Load [PATH_REDACTED]");
}

static void test_system_paths_stay_readable() {
    for (const char* path : {
             "/sys/kernel/debug/dri/1", "/dev/dri/card1", "/dev/null", "/proc/pressure/memory", "/proc/42/maps",
             "/proc is not mounted, I/O", "/usr/lib/a", "/usr/lib32/a", "/usr/lib64/a", "/usr/bin/kwin_wayland",
             "/usr/share/vulkan/icd.d/nvidia_icd.json", "/lib/modules/7.3.10/x.ko", "/lib64/ld-linux-x86-64.so.2",
             "/bin/sh", "/boot/vmlinuz-linux", "/etc/modprobe.d/nvidia.conf", "\"/usr/lib/a b\"", "/usr//lib/a",
             "\\/usr\\/lib\\/a", "/usr/lib/a.so in DPC/ISR", "/usr/bin:/usr/lib/x"}) {
        expect("Load " + std::string(path), "Load " + std::string(path));
    }
    // Same roots, personal content.
    for (const char* path : {
             "/usr/share/alice/x", "/etc/alice", "/usr/lib/a b/alice/x", "/usr/lib/../../games/x", "/sys/../games/x",
             "/proc/1/root/games/x", "/proc/1/cwd/x", "/proc/self/task/2/cwd/x", "/dev/shm/x", "/dev/mapper/x",
             "/dev/disk/by-label/Anna", "/dev/input/by-id/usb-serial", "/etc/NetworkManager/system-connections/Home",
             "/boot/0123456789abcdef0123456789abcdef/linux", "/usr/share/steamapps/x"}) {
        expect("Load " + std::string(path), "Load [PATH_REDACTED]");
    }
    expect("/etc/bob/x", "[PATH_REDACTED]", "bob");
}

static void test_relative_paths() {
    for (const char* path : {"./x", "../x", "../../x/y", "./../x", "..\\Games\\x", "..\\/x\\/y", "../My Games/x"}) {
        expect("Load " + std::string(path), "Load [PATH_REDACTED]");
        expect("\"" + std::string(path) + "\" next", "\"[PATH_REDACTED]\" next");
    }
    for (const char* text : {"cd ../ or ./", "wait... / next", "a/../b", "etc../x", "v1./2", ".."}) expect(text, text);
}

// A new absolute path is the only unquoted end that is certain without a delimiter:
// whatever follows is classified again on its own.
static void test_path_ends_where_the_next_one_starts() {
    expect("/games/a b.pak /usr/lib/x.so failed", "[PATH_REDACTED] /usr/lib/x.so failed");
    expect("/home/alice/lib:/usr/lib/x", "[PATH_REDACTED]:/usr/lib/x");
    expect("/games/a. /usr/lib/x", "[PATH_REDACTED]. /usr/lib/x");
    expect("/usr/lib/x.so /home/alice/y z", "/usr/lib/x.so [PATH_REDACTED]");
    expect("/games/x ../y ~/z", "[PATH_REDACTED] [PATH_REDACTED] [PATH_REDACTED]");
    expect("\"/games/a /usr/lib/x\" failed", "\"[PATH_REDACTED]\" failed");
    expect("/games/a\\ /usr/lib/x", "[PATH_REDACTED]");
    expect("/games/Z:/games/y", "[PATH_REDACTED]");
    expect("/games/G (x /usr/lib/y) z/w", "[PATH_REDACTED]");
    expect("/home/alice/My Games/save 1.dat then text", "[PATH_REDACTED]");
    expect("/home/alice/invoice.pdf Anna Rossi.pdf", "[PATH_REDACTED]");
    expect("/games/x https://example.org/a", "[PATH_REDACTED]");
}

static void test_text_that_must_not_change() {
    for (const char* text : {
             "DPC/ISR storm, I/O wait in softirq/NET_RX", "Read / write at 16:9 or 3/4", "nvidia_drm and amdgpu",
             "See https://aka.ms/stuttometer and http://example.com/usr/page", "Aion2.exe stalled 45.0 ms",
             "/sys/kernel/tracing is missing", "root cause: ntoskrnl.exe / mm", "Homestead /homestead", "N/A",
             "irq/129 nvidia", "1/2 on 23/12/2026", "23\\/12\\/2026", "https://example.org/a/b",
             "https:\\/\\/example.org\\/a\\/b", "https://example.org/a/-/b/c?x=/d/e", "steam://rungameid/730/x", "make -j/4", "///a/b", "// a/b", "/", "//", "/ /",
             "/homestead / a/b", "/homestead, a/b", "(see /homestead) a/b", "'/homestead' a/b", "9 /s on DPC/ISR",
             "+/- 3/4 or 50%/60%/70%", "s\xc3\xac/no/forse", "kworker/u32:1/x", "/games/", ""}) {
        expect(text, text);
    }
}

static void test_user_names() {
    // Under 4 characters: kept in prose (as upstream), always removed as a path component.
    expect("bob saw a bobsled stall", "bob saw a bobsled stall", "bob");
    expect("see games/bob/save and users\\bob", "see games/REDACTED/save and users\\REDACTED", "bob");
    expect("see games/bob, then x/bobby x/bob.txt", "see games/REDACTED, then x/bobby x/bob.txt", "bob");
    // "G:/x" is redacted as a drive path, which would leave "bob." alone.
    expect("see games/bob.G:/x", "see games/REDACTED.[PATH_REDACTED]", "bob");
    expect("DPC/ISR", "DPC/ISR", "isr");  // short names are case sensitive, like Linux accounts
    expect("Load /games/bob/x", "Load [PATH_REDACTED]", "bob");
    expect("User alice hit a stall", "User REDACTED hit a stall");
    // root is not a personal name: keep the word, still hide its home.
    expect("root cause in /root/notes", "root cause in [PATH_REDACTED]", "root");
    expect("Load /home/\xff\xfe user/\x80x", "Load [PATH_REDACTED]");
    expect("Load /home/jos\xc3\xa9/x", "Load [PATH_REDACTED]", "jos\xc3\xa9");
}

static void test_host_name() {
    using stuttometer::linux_impl::mark_sensitive_text;
    STUTTO_ASSERT(mark_sensitive_text("on gamingrig now", "", "gamingrig") == "on REDACTED now");
    STUTTO_ASSERT(mark_sensitive_text("gamingrigs", "", "gamingrig") == "gamingrigs");
    STUTTO_ASSERT(mark_sensitive_text("localhost pc", "", "localhost") == "localhost pc");
    STUTTO_ASSERT(mark_sensitive_text("on pc", "", "pc") == "on pc");

    // Inside the kernel release, or equal to a distribution ID, it does not identify the machine.
    const stuttometer::linux_impl::SystemNames arch{"7.3.10-1-custom", {"arch", "archlinux"}};
    const auto mark = [&](std::string_view text, std::string_view host) {
        return mark_sensitive_text(text, "", host, arch);
    };
    STUTTO_ASSERT(mark("on custom: 7.3.10-1-custom", "custom") == "on REDACTED: 7.3.10-1-custom");
    STUTTO_ASSERT(mark("7.3.9-1-custom", "custom") == "7.3.9-1-REDACTED");
    STUTTO_ASSERT(mark("linux-Arch on arch", "arch") == "linux-Arch on arch");
    STUTTO_ASSERT(mark("on ArchLinux", "archlinux") == "on ArchLinux");
    STUTTO_ASSERT(mark("7.3.10-1-custom", "gamingrig") == "7.3.10-1-custom");

    const stuttometer::linux_impl::SystemNames measured{"7.3.10-1-cachyos", {"cachyos", "arch"}};
    std::string_view user = "step325";
    const std::string text = "step325-pc kernel 7.3.10-1-cachyos";
    STUTTO_ASSERT(mark_sensitive_text(text, user, "cachyos", measured) == text);
}

static void test_os_release_ids() {
    using stuttometer::linux_impl::parse_os_ids;
    using Ids = std::vector<std::string>;
    STUTTO_ASSERT(parse_os_ids("NAME=\"X\"\nID=cachyos\nID_LIKE=arch\nBUILD_ID=rolling\n") == (Ids{"cachyos", "arch"}));
    STUTTO_ASSERT(parse_os_ids("ID_LIKE=\"rhel  fedora\"\r\nID='nobara'") == (Ids{"rhel", "fedora", "nobara"}));
    STUTTO_ASSERT(parse_os_ids("VARIANT_ID=x\n#ID=y\nID=\n\"").empty());
}

int main() {
    std::cout << "=== Stuttometer Linux redaction tests ===\n";
    try {
        test_prefixes();
        test_quotes_and_delimiters();
        test_measured_gaps();
        test_unknown_roots_are_redacted();
        test_system_paths_stay_readable();
        test_relative_paths();
        test_path_ends_where_the_next_one_starts();
        test_text_that_must_not_change();
        test_user_names();
        test_host_name();
        test_os_release_ids();
        STUTTO_ASSERT(g_mismatches == 0);
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        return 1;
    }
    std::cout << "All tests PASSED.\n";
    return 0;
}
