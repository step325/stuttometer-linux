// Checking the files to probe: maps lines and ELF files.
// No existing test covers ELF or /proc/<pid>/maps parsing.
#include "test_common.hpp"
#include "linux/capture/elf_symbols.hpp"
#include "linux/capture/process_maps.hpp"
#include "linux/capture/unique_fd.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>

#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <unistd.h>

using namespace stuttometer::linux_port;

#ifndef STT_FAKE_LIB_DIR
#error "STT_FAKE_LIB_DIR must point to the fake graphics libraries"
#endif

static const std::string LIB_DIR = STT_FAKE_LIB_DIR;

static void test_maps_lines() {
    const auto good = parse_mapping(
        "7f0000001000-7f0000003000 r-xp 00002000 00:23 252253340                  /usr/lib/a b.so");
    STUTTO_ASSERT(good && good->start == 0x7f0000001000 && good->end == 0x7f0000003000);
    STUTTO_ASSERT(good->file_offset == 0x2000 && good->inode == 252253340 && good->path == "/usr/lib/a b.so");
    STUTTO_ASSERT(!good->deleted);
    const auto stale = parse_mapping("1000-2000 r-xp 00000000 00:23 7 /usr/lib/libGL.so.1 (deleted)");
    STUTTO_ASSERT(stale && stale->deleted && stale->path == "/usr/lib/libGL.so.1");
    for (const char* line : {
             "", "x", "1000-2000", "1000-2000 r--p 00000000 00:23 7 /a",  // not executable
             "2000-1000 r-xp 00000000 00:23 7 /a",                         // inverted
             "1000-2000 r-xp 00000000 00:00 0 [vdso]", "1000-2000 r-xp 00000000 00:23 0 /a",
             "1000-2000 r-xp 00000000 00:23 7 ", "1000-2000 r-xp 00000000 00:23 7 a",
             "1000-2000 r-xp zz 00:23 7 /a", "1000-2000 r-xp 00000000 00:23",
             "11111111111111111-2000 r-xp 00000000 00:23 7 /a", "1000-2000 r-x"}) {
        STUTTO_ASSERT_MSG(!parse_mapping(line), line);
    }
    std::istringstream many("1000-2000 r-xp 00000000 00:23 7 /" + std::string(20000, 'a') +
                            "\n1000-2000 r-xp 00000000 00:23 7 /b\n");
    const auto kept = parse_mappings(many);
    STUTTO_ASSERT(kept.size() == 1 && kept[0].path == "/b");
}

static UniqueFd open_file(const std::string& path) {
    UniqueFd fd(open(path.c_str(), O_RDONLY | O_CLOEXEC));
    STUTTO_ASSERT_MSG(static_cast<bool>(fd), path);
    return fd;
}

static void test_elf_symbols() {
    const UniqueFd fd = open_file(LIB_DIR + "/libfakevulkan.so");
    const auto elf = ElfFile::read(fd.get());
    STUTTO_ASSERT(elf && !elf->is_32bit() && elf->soname() == "libvulkan.so.1");
    const auto offset = elf->find_function("vkQueuePresentKHR");
    STUTTO_ASSERT(offset && elf->is_code_offset(*offset));

    // The dynamic linker must agree on where the function is.
    void* library = dlopen((LIB_DIR + "/libfakevulkan.so").c_str(), RTLD_NOW | RTLD_LOCAL);
    STUTTO_ASSERT(library != nullptr);
    const auto address = reinterpret_cast<uint64_t>(dlsym(library, "vkQueuePresentKHR"));
    bool found = false;
    for (const FileMapping& mapping : read_mappings(static_cast<uint32_t>(getpid()))) {
        if (address >= mapping.start && address < mapping.end) {
            found = address - mapping.start + mapping.file_offset == *offset;
        }
    }
    STUTTO_ASSERT(found);

    STUTTO_ASSERT(!elf->find_function("vkQueuePresent"));      // a prefix is not a match
    STUTTO_ASSERT(!elf->find_function("fake_icd_get_proc_addr"));  // imported, not defined here
    STUTTO_ASSERT(!elf->is_code_offset(0) && !elf->is_code_offset(UINT64_MAX));
}

static std::string read_all(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Any input must give an answer or a refusal, never a crash (run under ASan and UBSan).
static void test_hostile_elf(const std::filesystem::path& dir) {
    const std::string original = read_all(LIB_DIR + "/libfakevulkan.so");
    const std::string path = dir / "broken.so";
    const auto attempt = [&](const std::string& bytes) {
        std::ofstream(path, std::ios::binary) << bytes;
        const UniqueFd fd = open_file(path);
        const auto elf = ElfFile::read(fd.get());
        if (!elf) return false;
        elf->soname();
        elf->find_function("vkQueuePresentKHR");
        return true;
    };
    STUTTO_ASSERT(attempt(original));
    for (const size_t size : {0U, 3U, 16U, 63U, 64U, 100U, 500U}) attempt(original.substr(0, size));
    for (size_t size = 1000; size < original.size(); size += 997) attempt(original.substr(0, size));
    uint32_t state = 1;
    for (int round = 0; round < 3000; ++round) {
        std::string bytes = original;
        for (int i = 0; i < 4; ++i) {
            state = state * 1664525U + 1013904223U;
            // Mostly headers: that is where offsets and counts live.
            const size_t span = (state & 1U) != 0 ? 1200 : bytes.size();
            const size_t from_end = (state & 2U) != 0 ? bytes.size() - span : 0;
            bytes[from_end + (state >> 8) % span] = static_cast<char>(state >> 3);
        }
        attempt(bytes);
    }
    std::string other = original;
    other[EI_CLASS] = ELFCLASS32;  // class and machine disagree
    STUTTO_ASSERT(!attempt(other));
    other = original;
    other[EI_DATA] = ELFDATA2MSB;
    STUTTO_ASSERT(!attempt(other));
}

int main() {
    std::cout << "=== Stuttometer Linux probe resolver tests ===\n";
    std::string dir = std::filesystem::temp_directory_path() / "stt_probe_XXXXXX";
    if (mkdtemp(dir.data()) == nullptr) return 1;
    int code = 0;
    try {
        test_maps_lines();
        test_elf_symbols();
        test_hostile_elf(dir);
        std::cout << "All tests PASSED.\n";
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        code = 1;
    }
    std::filesystem::remove_all(dir);
    return code;
}
