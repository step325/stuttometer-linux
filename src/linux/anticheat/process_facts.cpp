// What /proc tells about a game. Everything here is chosen by the game: lengths and counts are limited.
#include "linux/anticheat/game_location.hpp"

#include <array>
#include <charconv>
#include <chrono>
#include <climits>
#include <fstream>
#include <functional>
#include <thread>

#include <unistd.h>

namespace stuttometer::linux_port {

namespace {

constexpr size_t MAX_ENVIRONMENT_BYTES = 4 << 20;  // the kernel allows more: such a process stays unread
constexpr size_t MAX_ARGUMENTS_BYTES = 1 << 20;
constexpr size_t MAX_LINE_BYTES = 8192;
constexpr size_t MAX_LINES = 262'144;
constexpr int EXEC_ATTEMPTS = 20;
constexpr std::chrono::milliseconds EXEC_PAUSE{1};
constexpr std::string_view DELETED_SUFFIX = " (deleted)";

// nullopt when the file cannot be read, or is larger than the limit.
std::optional<std::string> read_whole(const std::string& path, size_t limit) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    std::string text;
    std::array<char, 16384> chunk{};
    while (file.read(chunk.data(), chunk.size()) || file.gcount() > 0) {
        text.append(chunk.data(), static_cast<size_t>(file.gcount()));
        if (text.size() > limit) return std::nullopt;
    }
    return text;
}

std::string read_link(const std::string& path) {
    std::array<char, PATH_MAX> target{};
    const ssize_t length = readlink(path.c_str(), target.data(), target.size());
    std::string text(target.data(), length > 0 ? static_cast<size_t>(length) : 0);
    if (text.ends_with(DELETED_SUFFIX)) text.resize(text.size() - DELETED_SUFFIX.size());
    return text;
}

void for_each_item(std::string_view text, const std::function<void(std::string_view)>& handle) {
    while (!text.empty()) {
        const size_t end = text.find('\0');
        handle(text.substr(0, end));
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    }
}

} // namespace

std::optional<uint32_t> parse_positive_number(std::string_view text) noexcept {
    uint32_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || value == 0) return std::nullopt;
    return value;
}

void parse_environment(std::string_view text, ProcessFacts& facts) {
    std::string proton_data;
    for_each_item(text, [&](std::string_view item) {
        const size_t equals = item.find('=');
        if (equals == std::string_view::npos) return;
        const std::string_view name = item.substr(0, equals), value = item.substr(equals + 1);
        if (name == "SteamAppId" || name == "SteamGameId" || name == "STEAM_COMPAT_APP_ID") {
            if (!facts.steam_app_id) facts.steam_app_id = parse_positive_number(value);  // 0 or 64 bits: not a Steam game
        } else if (name == "STEAM_COMPAT_INSTALL_PATH") {
            facts.install_path = value;
        } else if (name == "WINEPREFIX") {
            facts.wine_prefix = value;
        } else if (name == "STEAM_COMPAT_DATA_PATH") {
            proton_data = value;
        }
    });
    if (facts.wine_prefix.empty() && !proton_data.empty()) facts.wine_prefix = proton_data + "/pfx";
}

std::optional<std::vector<std::string>> read_mapped_files(uint32_t pid) {
    std::ifstream maps("/proc/" + std::to_string(pid) + "/maps");
    std::vector<std::string> files;
    std::string line;
    size_t count = 0;
    for (; count < MAX_LINES && std::getline(maps, line); ++count) {
        // Five fields without a slash come before the path; the path may hold anything.
        const size_t slash = line.find('/');
        if (slash == std::string::npos || line.size() > MAX_LINE_BYTES) continue;
        std::string_view path = std::string_view(line).substr(slash);
        if (path.ends_with(DELETED_SUFFIX)) path.remove_suffix(DELETED_SUFFIX.size());
        if (files.empty() || files.back() != path) files.emplace_back(path);
    }
    if (count == 0 || count == MAX_LINES) return std::nullopt;  // no access, a zombie, or more than we read
    return files;
}

ProcessFacts read_process_facts(uint32_t pid) {
    const std::string dir = "/proc/" + std::to_string(pid);
    ProcessFacts facts;
    facts.executable = read_link(dir + "/exe");
    facts.working_dir = read_link(dir + "/cwd");
    // Right after an exec both texts are empty for a moment. Taken as they are, a game known only by its Steam
    // number would pass. Really empty arguments do not exist, a really empty environment does.
    std::optional<std::string> arguments, environment;
    for (int attempt = 0; attempt < EXEC_ATTEMPTS; ++attempt) {
        if (attempt > 0) std::this_thread::sleep_for(EXEC_PAUSE);
        arguments = read_whole(dir + "/cmdline", MAX_ARGUMENTS_BYTES);
        environment = read_whole(dir + "/environ", MAX_ENVIRONMENT_BYTES);
        if (!arguments || !environment || (!arguments->empty() && !environment->empty())) break;
    }
    if (arguments) for_each_item(*arguments, [&](std::string_view item) { facts.arguments.emplace_back(item); });
    if (environment) parse_environment(*environment, facts);
    auto files = read_mapped_files(pid);
    const bool is_started = !arguments || !arguments->empty();
    facts.readable = is_started && environment.has_value() && files.has_value() && !facts.executable.empty();
    if (files) facts.mapped_files = std::move(*files);
    return facts;
}

} // namespace stuttometer::linux_port
