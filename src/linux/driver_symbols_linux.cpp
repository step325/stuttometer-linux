// Kernel address table from /proc/modules and /proc/kallsyms. The shared resolver
// attributes an address to the closest entry below it, so every gap is closed by
// an entry with an empty name.
#include "linux/platform_internal.hpp"
#include "linux/capture/routine_names.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <map>
#include <sstream>

namespace stuttometer::linux_impl {

namespace {

uint64_t parse_number(std::string_view text, int base) noexcept {
    if (base == 16 && text.substr(0, 2) == "0x") text.remove_prefix(2);
    uint64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value, base);
    return result.ec == std::errc{} ? value : 0;
}

using AddressMap = std::map<uint64_t, std::string>;

void add_region(AddressMap& regions, uint64_t start, uint64_t end, const std::string& name) {
    if (start == 0) return;
    regions[start] = name;                       // a real region replaces a gap marker
    if (end > start) regions.try_emplace(end);   // gap marker, never replaces a region
}

// Core kernel text is bounded by the _text and _etext symbols.
void add_core_kernel(AddressMap& regions, std::istream& kallsyms) {
    uint64_t text = 0;
    std::string line;
    while (std::getline(kallsyms, line)) {
        std::istringstream fields(line);
        std::string address, type, symbol;
        if (!(fields >> address >> type >> symbol)) continue;
        if (symbol == "_text" || (symbol == "_stext" && text == 0)) {
            text = parse_number(address, 16);
        } else if (symbol == "_etext") {
            add_region(regions, text, parse_number(address, 16), "vmlinux");
            return;
        }
    }
}

} // namespace

std::vector<DriverSymbolResolver::DriverEntry> parse_kernel_modules(std::istream& modules,
                                                                    std::istream& kallsyms) {
    AddressMap regions;
    bool listed = false;
    std::string line;
    while (std::getline(modules, line)) {
        std::istringstream fields(line);
        std::string name, size, refs, users, state, address;
        if (!(fields >> name >> size >> refs >> users >> state >> address)) continue;
        listed = true;
        const uint64_t start = parse_number(address, 16);
        add_region(regions, start, start + parse_number(size, 10), sanitize_utf8(name));
    }
    // All module addresses zero means the kernel hides pointers: kallsyms would too.
    if (!listed || !regions.empty()) add_core_kernel(regions, kallsyms);

    std::vector<DriverSymbolResolver::DriverEntry> table;
    table.reserve(regions.size());
    for (auto it = regions.rbegin(); it != regions.rend(); ++it) {
        table.push_back({it->first, it->second});
    }
    return table;
}

std::vector<DriverSymbolResolver::DriverEntry> load_kernel_modules() {
    std::ifstream modules("/proc/modules");
    std::ifstream kallsyms("/proc/kallsyms");
    auto table = parse_kernel_modules(modules, kallsyms);
    linux_port::append_routine_names(table);
    return table;
}

} // namespace stuttometer::linux_impl
