#include "linux/mangohud/log_finder.hpp"

#include <array>
#include <filesystem>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "linux/mangohud/log_parser.hpp"

namespace stuttometer::linux_port {

namespace {

namespace fs = std::filesystem;

constexpr size_t MAX_OPEN_FILES = 100'000;
constexpr size_t HEADER_BYTES = 16 * 1024;

bool has_log_name(const std::string& path) { return path.ends_with(".csv") && !path.ends_with("_summary.csv"); }

// A game may well write other tables: the columns decide.
bool has_log_header(int fd) {
    std::array<char, HEADER_BYTES> bytes{};
    const ssize_t count = pread(fd, bytes.data(), bytes.size(), 0);
    std::string_view text(bytes.data(), count > 0 ? static_cast<size_t>(count) : 0);
    MangoHudParser parser;
    MangoHudRow row;
    for (size_t end = text.find('\n'); end != std::string_view::npos && !parser.has_header(); end = text.find('\n')) {
        parser.parse(text.substr(0, end), row);
        text.remove_prefix(end + 1);
    }
    return parser.has_header();
}

} // namespace

LogSearch find_mangohud_log(uint32_t pid, const LogId& current, const std::string& proc_root) {
    LogSearch result;
    std::error_code error;
    size_t count = 0;
    const fs::path dir = proc_root + "/" + std::to_string(pid) + "/fd";
    for (fs::directory_iterator item(dir, error), end; !error && item != end; item.increment(error)) {
        if (++count > MAX_OPEN_FILES) break;
        std::error_code failed;
        const std::string target = fs::read_symlink(item->path(), failed).string();
        struct stat info {};
        // Checked before it is opened: opening a device or a pipe can have an effect.
        if (failed || !has_log_name(target) || stat(item->path().c_str(), &info) != 0 || !S_ISREG(info.st_mode)) continue;
        const LogId id{info.st_dev, info.st_ino};
        if (id == current) {
            result.is_current_open = true;
            continue;
        }
        UniqueFd file(open(item->path().c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY));
        if (!file || fstat(file.get(), &info) != 0 || LogId{info.st_dev, info.st_ino} != id) continue;
        if (!has_log_header(file.get())) continue;
        result.file = std::move(file);
        result.id = id;
    }
    return result;
}

} // namespace stuttometer::linux_port
