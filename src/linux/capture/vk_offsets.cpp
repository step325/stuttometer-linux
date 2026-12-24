#include "linux/capture/vk_offsets.hpp"

#include <algorithm>
#include <charconv>
#include <optional>

namespace stuttometer::linux_port {

namespace {

constexpr std::string_view HEADER = "stt-vkprobe 1";
constexpr size_t MAX_SITES = 64;
constexpr size_t MAX_GPUS = 16;
constexpr size_t MAX_PATH_BYTES = 4096;
constexpr uint64_t MAX_FILE_OFFSET = 1ULL << 40;

bool is_clean_text(std::string_view text) noexcept {
    return std::none_of(text.begin(), text.end(), [](unsigned char c) { return c < 0x20 || c == 0x7F; });
}

std::optional<uint64_t> take_decimal(std::string_view& text) noexcept {
    uint64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    const auto used = static_cast<size_t>(result.ptr - text.data());
    if (result.ec != std::errc{} || used >= text.size() || text[used] != ' ') return std::nullopt;
    text.remove_prefix(used + 1);
    return value;
}

// "site <api> <device> <inode> <offset> <path>"
bool parse_site(std::string_view text, std::vector<DriverFile>& files) {
    const auto api = take_decimal(text);
    const auto device = take_decimal(text);
    const auto inode = take_decimal(text);
    const auto offset = take_decimal(text);
    if (!api || !device || !inode || !offset || *inode == 0 || *offset == 0 || *offset >= MAX_FILE_OFFSET) return false;
    if (*api != STT_API_VK_PRESENT && *api != STT_API_VK_GRAPHICS_PIPELINE && *api != STT_API_VK_COMPUTE_PIPELINE) {
        return false;
    }
    if (text.empty() || text.front() != '/' || text.size() >= MAX_PATH_BYTES) return false;

    auto file = std::find_if(files.begin(), files.end(), [&](const DriverFile& known) {
        return known.device == *device && known.inode == *inode;
    });
    if (file == files.end()) file = files.insert(file, DriverFile{*device, *inode, std::string(text), {}});
    file->sites.push_back({*offset, static_cast<stt_api>(*api), false});
    return true;
}

} // namespace

bool parse_driver_offsets(std::string_view output, DriverOffsets& result) {
    DriverOffsets parsed;
    size_t line_number = 0;
    size_t site_count = 0;
    bool complete = false;
    while (!output.empty()) {
        const size_t end = output.find('\n');
        if (end == std::string_view::npos || complete) return false;
        const std::string_view line = output.substr(0, end);
        output.remove_prefix(end + 1);
        if (!is_clean_text(line)) return false;
        if (line_number++ == 0) {
            if (line != HEADER) return false;
        } else if (line == "end") {
            complete = true;
        } else if (line.starts_with("gpu ")) {
            if (parsed.gpus.size() >= MAX_GPUS) return false;
            parsed.gpus.emplace_back(line.substr(4));
        } else if (!line.starts_with("site ") || ++site_count > MAX_SITES || !parse_site(line.substr(5), parsed.files)) {
            return false;
        }
    }
    if (!complete) return false;
    result = std::move(parsed);
    return true;
}

void merge_driver_offsets(DriverOffsets& result, const DriverOffsets& found) {
    for (const std::string& gpu : found.gpus) {
        if (std::find(result.gpus.begin(), result.gpus.end(), gpu) == result.gpus.end()) result.gpus.push_back(gpu);
    }
    for (const DriverFile& file : found.files) {
        auto known = std::find_if(result.files.begin(), result.files.end(), [&](const DriverFile& item) {
            return item.device == file.device && item.inode == file.inode;
        });
        if (known == result.files.end()) {
            result.files.push_back(file);
            continue;
        }
        for (const CallSite& site : file.sites) {
            const bool present = std::any_of(known->sites.begin(), known->sites.end(), [&](const CallSite& item) {
                return item.file_offset == site.file_offset && item.api == site.api;
            });
            if (!present) known->sites.push_back(site);
        }
    }
    if (result.files.empty() && result.error.empty()) result.error = found.error;
    if (!result.files.empty()) result.error.clear();
}

} // namespace stuttometer::linux_port
