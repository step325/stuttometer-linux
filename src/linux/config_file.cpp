#include "linux/config_file.hpp"

#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace stuttometer::linux_port {

namespace {

constexpr size_t MAX_CONFIG_BYTES = 1024 * 1024;

std::optional<std::string> read_open_file(int fd, std::string& error) {
    struct stat info {};
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)) {
        error = "it is not a regular file";
        return std::nullopt;
    }
    std::string text(MAX_CONFIG_BYTES + 1, '\0');
    size_t size = 0;
    while (size < text.size()) {
        const ssize_t length = read(fd, text.data() + size, text.size() - size);
        if (length < 0 && errno == EINTR) continue;
        if (length < 0) {
            error = std::strerror(errno);
            return std::nullopt;
        }
        if (length == 0) break;
        size += static_cast<size_t>(length);
    }
    if (size > MAX_CONFIG_BYTES) {
        error = "it is larger than 1 MiB";
        return std::nullopt;
    }
    text.resize(size);
    return text;
}

} // namespace

std::optional<std::string> read_config_file(const std::filesystem::path& path, std::string& error) {
    // O_NONBLOCK: opening a FIFO must not wait for a writer.
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) {
        error = std::strerror(errno);
        return std::nullopt;
    }
    std::optional<std::string> text = read_open_file(fd, error);
    close(fd);
    return text;
}

} // namespace stuttometer::linux_port
