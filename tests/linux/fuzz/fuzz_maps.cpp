// /proc/<pid>/maps (src/linux/capture/process_maps.cpp): the input is the whole file. Paths
// are chosen by the traced process.
#include "fuzz_common.hpp"
#include "linux/capture/process_maps.hpp"

#include <algorithm>
#include <sstream>

using namespace stuttometer::linux_port;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    const std::string text(stt_fuzz::as_text(data, size));
    (void)parse_mapping(text);  // a line may hold any byte, even a newline

    std::istringstream stream(text);
    const std::vector<FileMapping> mappings = parse_mappings(stream);
    FUZZ_CHECK(mappings.size() <= static_cast<size_t>(std::count(text.begin(), text.end(), '\n')) + 1);
    for (const FileMapping& mapping : mappings) {
        FUZZ_CHECK(mapping.end > mapping.start && mapping.inode != 0);
        FUZZ_CHECK(mapping.path.starts_with('/') && mapping.path.size() <= 8192);
    }
    return 0;
}
