#pragma once

// Minimal ELF reader for files chosen by the traced process: every offset and size is
// checked, reads are bounded, nothing is mapped or executed.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace stuttometer::linux_port {

class ElfFile {
public:
    // fd stays owned by the caller and must outlive the object. x86-64 and i386 only.
    static std::optional<ElfFile> read(int fd);

    bool is_32bit() const noexcept { return is_32bit_; }

    // DT_SONAME, empty when absent.
    std::string soname() const;

    // File offset of a defined function in .dynsym, or in .symtab when not exported.
    std::optional<uint64_t> find_function(std::string_view name) const;

    // Only code may be probed.
    bool is_code_offset(uint64_t file_offset) const noexcept;

private:
    struct Segment {
        uint64_t file_offset{0};
        uint64_t address{0};
        uint64_t size{0};
        bool executable{false};
    };
    struct Section {
        uint32_t type{0};
        uint32_t link{0};
        uint64_t file_offset{0};
        uint64_t size{0};
    };

    explicit ElfFile(int fd) noexcept : fd_(fd) {}
    template <typename Layout> bool parse_headers();
    template <typename Layout> std::string read_soname() const;
    template <typename Layout> std::optional<uint64_t> search_symbols(const Section& table, std::string_view name) const;
    bool read_bytes(uint64_t offset, void* out, size_t size) const noexcept;
    template <typename Item> bool read_items(const Section& section, size_t max_bytes, std::vector<Item>& out) const;
    std::optional<uint64_t> code_offset(uint64_t address) const noexcept;

    int fd_;
    bool is_32bit_{false};
    std::vector<Segment> segments_;
    std::vector<Section> sections_;
};

} // namespace stuttometer::linux_port
