#pragma once

// Reads the text format of Steam's own files (libraryfolders.vdf, appmanifest_*.acf). Any program of
// the user can write them, so sizes, numbers and depth are limited and nothing recurses.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace stuttometer::launcher {

inline constexpr size_t MAX_VDF_ENTRIES = 20'000;
inline constexpr size_t MAX_VDF_TOKEN = 4096;
inline constexpr size_t MAX_VDF_DEPTH = 16;

struct VdfEntry {
    int parent{-1};  // index of the section it is in; -1 at the top
    bool is_section{false};
    std::string key;
    std::string value;  // empty for a section
};

class VdfDocument {
public:
    explicit VdfDocument(std::vector<VdfEntry> entries) : entries_(std::move(entries)) {}

    const std::vector<VdfEntry>& entries() const noexcept { return entries_; }
    // Keys are compared without case, as Steam does. The first match counts.
    std::optional<int> find_section(int parent, std::string_view key) const;
    std::optional<std::string> find_value(int parent, std::string_view key) const;

private:
    std::optional<int> find(int parent, std::string_view key, bool is_section) const;

    std::vector<VdfEntry> entries_;
};

// nullopt for text that is cut off, not balanced or beyond a limit.
std::optional<VdfDocument> parse_vdf(std::string_view text);

} // namespace stuttometer::launcher
