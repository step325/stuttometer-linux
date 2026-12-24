// Output of stuttometer-vkprobe (src/linux/capture/vk_offsets.cpp). The GPU driver runs in
// that process and could print anything.
#include "fuzz_common.hpp"
#include "linux/capture/vk_offsets.hpp"

#include <algorithm>

using namespace stuttometer::linux_port;

namespace {

bool is_clean(std::string_view text) {
    return std::none_of(text.begin(), text.end(), [](unsigned char c) { return c < 0x20 || c == 0x7F; });
}

size_t check_files(const DriverOffsets& offsets) {
    size_t sites = 0;
    for (const DriverFile& file : offsets.files) {
        FUZZ_CHECK(file.path.starts_with('/') && file.path.size() < 4096 && is_clean(file.path));
        FUZZ_CHECK(file.inode != 0 && !file.sites.empty());
        for (const CallSite& site : file.sites) FUZZ_CHECK(site.file_offset != 0 && site.file_offset < (1ULL << 40));
        sites += file.sites.size();
    }
    return sites;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    // A form feed separates the output of the two runs; it is never valid inside one.
    std::string_view text = stt_fuzz::as_text(data, size);
    DriverOffsets merged;
    size_t sites = 0;
    for (int run = 0; run < 2; ++run) {
        DriverOffsets found;
        if (!parse_driver_offsets(stt_fuzz::take_until(text, '\f'), found)) {
            FUZZ_CHECK(found.files.empty() && found.gpus.empty());
            found.error = "invalid output";
        }
        FUZZ_CHECK(found.gpus.size() <= 16 && std::all_of(found.gpus.begin(), found.gpus.end(), is_clean));
        const size_t added = check_files(found);
        FUZZ_CHECK(added <= 64);
        sites += added;
        merge_driver_offsets(merged, found);
    }
    FUZZ_CHECK(check_files(merged) <= sites);
    FUZZ_CHECK(merged.files.empty() || merged.error.empty());

    const size_t files = merged.files.size();
    merge_driver_offsets(merged, DriverOffsets(merged));
    FUZZ_CHECK(merged.files.size() == files);  // merging the same answer changes nothing
    return 0;
}
