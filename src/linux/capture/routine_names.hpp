#pragma once

// Printable names for the handlers that take the place of Windows driver routines.
// Records carry a token in routine_addr, never a kernel address: reports are shared by
// users and must not reveal the kernel memory layout.

#include <cstdint>
#include <string_view>
#include <vector>

#include "stuttometer/privilege_utils.hpp"

namespace stuttometer::linux_port {

enum class RoutineKind : uint8_t { SOFTIRQ = 1, IRQ = 2, DISK = 3, FILE = 4 };

constexpr uint64_t make_token(RoutineKind kind, uint64_t id) noexcept {
    return (0x5354ULL << 48) | (static_cast<uint64_t>(kind) << 40) | (id & 0xFFFFFFFFFFULL);
}

uint64_t softirq_token(uint32_t vector) noexcept;

// Registers the handler name on first sight. One writer thread; lock-free for readers.
// Only the first 15 bytes of the name are kept.
uint64_t irq_token(uint32_t irq, std::string_view name) noexcept;

// Appends every known name in the descending order DriverSymbolResolver expects.
void append_routine_names(std::vector<DriverSymbolResolver::DriverEntry>& table);

} // namespace stuttometer::linux_port
