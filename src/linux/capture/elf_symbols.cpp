#include "linux/capture/elf_symbols.hpp"

#include <algorithm>
#include <cstring>

#include <elf.h>
#include <unistd.h>

namespace stuttometer::linux_port {

namespace {

constexpr size_t MAX_PROGRAM_HEADERS = 256;
constexpr size_t MAX_SECTIONS = 4096;
// The observed process picks the file, so the work per name is bounded: one table of each kind,
// as every linker writes them. Driver libraries stay far below these sizes.
constexpr size_t MAX_SYMBOL_BYTES = 16U << 20;
constexpr size_t MAX_STRING_BYTES = 16U << 20;
constexpr size_t MAX_DYNAMIC_BYTES = 1U << 16;

struct Layout64 {
    using Header = Elf64_Ehdr;
    using Program = Elf64_Phdr;
    using SectionHeader = Elf64_Shdr;
    using Symbol = Elf64_Sym;
    using Dynamic = Elf64_Dyn;
    static constexpr uint16_t MACHINE = EM_X86_64;
};

struct Layout32 {
    using Header = Elf32_Ehdr;
    using Program = Elf32_Phdr;
    using SectionHeader = Elf32_Shdr;
    using Symbol = Elf32_Sym;
    using Dynamic = Elf32_Dyn;
    static constexpr uint16_t MACHINE = EM_386;
};

bool matches_at(const std::vector<char>& strings, uint64_t offset, std::string_view name) noexcept {
    return offset < strings.size() && strings.size() - offset > name.size() &&
           std::memcmp(strings.data() + offset, name.data(), name.size()) == 0 && strings[offset + name.size()] == '\0';
}

} // namespace

bool ElfFile::read_bytes(uint64_t offset, void* out, size_t size) const noexcept {
    if (offset > static_cast<uint64_t>(INT64_MAX) - size) return false;
    auto* cursor = static_cast<char*>(out);
    while (size > 0) {
        const ssize_t count = pread(fd_, cursor, size, static_cast<off_t>(offset));
        if (count <= 0) return false;
        cursor += count;
        offset += static_cast<uint64_t>(count);
        size -= static_cast<size_t>(count);
    }
    return true;
}

template <typename Item>
bool ElfFile::read_items(const Section& section, size_t max_bytes, std::vector<Item>& out) const {
    // The file must really hold the last byte before memory is reserved for the table.
    char probe = 0;
    if (section.size == 0 || section.size > max_bytes || section.file_offset > UINT64_MAX - section.size) return false;
    if (!read_bytes(section.file_offset + section.size - 1, &probe, 1)) return false;
    out.resize(static_cast<size_t>(section.size) / sizeof(Item));
    return read_bytes(section.file_offset, out.data(), out.size() * sizeof(Item));
}

template <typename Layout>
bool ElfFile::parse_headers() {
    typename Layout::Header header{};
    if (!read_bytes(0, &header, sizeof(header)) || header.e_machine != Layout::MACHINE) return false;
    if (header.e_type != ET_DYN && header.e_type != ET_EXEC) return false;
    if (header.e_phentsize != sizeof(typename Layout::Program) || header.e_phnum > MAX_PROGRAM_HEADERS) return false;

    std::vector<typename Layout::Program> programs(header.e_phnum);
    if (!read_bytes(header.e_phoff, programs.data(), programs.size() * sizeof(programs[0]))) return false;
    for (const auto& item : programs) {
        if (item.p_type != PT_LOAD) continue;
        segments_.push_back({item.p_offset, item.p_vaddr, item.p_filesz, (item.p_flags & PF_X) != 0});
    }

    // Without section headers offsets can still be checked, only names are unavailable.
    if (header.e_shentsize != sizeof(typename Layout::SectionHeader) || header.e_shnum > MAX_SECTIONS) return true;
    std::vector<typename Layout::SectionHeader> headers(header.e_shnum);
    if (!read_bytes(header.e_shoff, headers.data(), headers.size() * sizeof(headers[0]))) return true;
    for (const auto& item : headers) sections_.push_back({item.sh_type, item.sh_link, item.sh_offset, item.sh_size});
    return true;
}

std::optional<ElfFile> ElfFile::read(int fd) {
    ElfFile file(fd);
    unsigned char ident[EI_NIDENT]{};
    if (!file.read_bytes(0, ident, sizeof(ident)) || std::memcmp(ident, ELFMAG, SELFMAG) != 0) return std::nullopt;
    if (ident[EI_DATA] != ELFDATA2LSB) return std::nullopt;
    file.is_32bit_ = ident[EI_CLASS] == ELFCLASS32;
    if (!file.is_32bit_ && ident[EI_CLASS] != ELFCLASS64) return std::nullopt;
    const bool valid = file.is_32bit_ ? file.parse_headers<Layout32>() : file.parse_headers<Layout64>();
    if (!valid) return std::nullopt;
    return file;
}

template <typename Layout>
std::string ElfFile::read_soname() const {
    for (const Section& section : sections_) {
        std::vector<typename Layout::Dynamic> entries;
        if (section.type != SHT_DYNAMIC || section.link >= sections_.size()) continue;
        if (!read_items(section, MAX_DYNAMIC_BYTES, entries)) return {};
        for (const auto& entry : entries) {
            if (entry.d_tag != DT_SONAME) continue;
            const Section& strings = sections_[section.link];
            char name[256]{};
            const uint64_t offset = entry.d_un.d_val;
            if (offset >= strings.size || strings.file_offset > UINT64_MAX - offset) return {};
            const size_t available = static_cast<size_t>(std::min<uint64_t>(sizeof(name) - 1, strings.size - offset));
            return read_bytes(strings.file_offset + offset, name, available) ? std::string(name) : std::string();
        }
    }
    return {};
}

std::string ElfFile::soname() const {
    return is_32bit_ ? read_soname<Layout32>() : read_soname<Layout64>();
}

std::optional<uint64_t> ElfFile::code_offset(uint64_t address) const noexcept {
    for (const Segment& segment : segments_) {
        if (segment.executable && address >= segment.address && address - segment.address < segment.size) {
            return address - segment.address + segment.file_offset;
        }
    }
    return std::nullopt;
}

bool ElfFile::is_code_offset(uint64_t file_offset) const noexcept {
    for (const Segment& segment : segments_) {
        if (segment.executable && file_offset >= segment.file_offset &&
            file_offset - segment.file_offset < segment.size) {
            return true;
        }
    }
    return false;
}

template <typename Layout>
std::optional<uint64_t> ElfFile::search_symbols(const Section& table, std::string_view name) const {
    std::vector<typename Layout::Symbol> symbols;
    std::vector<char> strings;
    if (table.link >= sections_.size() || !read_items(table, MAX_SYMBOL_BYTES, symbols)) return std::nullopt;
    if (!read_items(sections_[table.link], MAX_STRING_BYTES, strings)) return std::nullopt;
    for (const auto& symbol : symbols) {
        if (ELF64_ST_TYPE(symbol.st_info) != STT_FUNC || symbol.st_shndx == SHN_UNDEF) continue;
        if (matches_at(strings, symbol.st_name, name)) return code_offset(symbol.st_value);
    }
    return std::nullopt;
}

std::optional<uint64_t> ElfFile::find_function(std::string_view name) const {
    for (const uint32_t wanted : {SHT_DYNSYM, SHT_SYMTAB}) {
        const auto table = std::find_if(sections_.begin(), sections_.end(),
                                        [wanted](const Section& section) { return section.type == wanted; });
        if (table == sections_.end()) continue;
        const auto found = is_32bit_ ? search_symbols<Layout32>(*table, name) : search_symbols<Layout64>(*table, name);
        if (found) return found;
    }
    return std::nullopt;
}

} // namespace stuttometer::linux_port
