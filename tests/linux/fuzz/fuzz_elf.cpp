// ELF reader (src/linux/capture/elf_symbols.cpp): the input is the whole file. The traced
// process chooses which files get here, so every byte is hostile.
#include "fuzz_common.hpp"
#include "linux/capture/elf_symbols.hpp"

#include <sys/mman.h>
#include <unistd.h>

using stuttometer::linux_port::ElfFile;

namespace {

// A sparse file is large at no cost for its author. An input whose last byte is 'S' gets zeros
// up to this size, more than the largest table the reader accepts. The stored regression has
// 256 symbol tables of 16 MiB that overlap: 17 KB of input, once gigabytes of reads.
constexpr off_t SPARSE_BYTES = 64 << 20;

int open_input(const uint8_t* data, size_t size) {
    static const int fd = memfd_create("fuzz_elf", MFD_CLOEXEC);
    FUZZ_CHECK(fd >= 0 && ftruncate(fd, 0) == 0);
    FUZZ_CHECK(pwrite(fd, data, size, 0) == static_cast<ssize_t>(size));
    if (size > 0 && data[size - 1] == 'S') FUZZ_CHECK(ftruncate(fd, SPARSE_BYTES) == 0);
    return fd;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    const auto elf = ElfFile::read(open_input(data, size));
    if (!elf) return 0;
    FUZZ_CHECK(elf->soname().size() < 256);
    for (const char* name : {"vkQueuePresentKHR", "eglSwapBuffers", ""}) {
        if (const auto offset = elf->find_function(name)) (void)elf->is_code_offset(*offset);
    }
    (void)elf->is_code_offset(0);
    (void)elf->is_code_offset(UINT64_MAX);
    return 0;
}
