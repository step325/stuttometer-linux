#include "linux/capture/routine_names.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>

#include "linux/platform_internal.hpp"

namespace stuttometer::linux_port {

namespace {

constexpr std::array<const char*, 10> SOFTIRQ_NAMES{"HI",       "TIMER",   "NET_TX", "NET_RX",  "BLOCK",
                                                    "IRQ_POLL", "TASKLET", "SCHED",  "HRTIMER", "RCU"};
constexpr size_t IRQ_SLOTS = 512;
constexpr uint32_t ID_SHIFT = 4;           // leaves room for the gap entry after each name
constexpr uint32_t VARIANT_SHIFT = 24;     // shared lines: one line number, several handlers
constexpr uint32_t OTHER_IRQ = 0x00FFFFFF; // table full

struct IrqSlot {
    std::atomic<bool> used{false};
    uint32_t irq{0};
    uint32_t variant{0};
    char name[16]{};
};

std::array<IrqSlot, IRQ_SLOTS> g_irqs;

uint64_t irq_slot_token(uint32_t irq, uint32_t variant) noexcept {
    const uint64_t id = (static_cast<uint64_t>(variant) << VARIANT_SHIFT) | (irq & OTHER_IRQ);
    return make_token(RoutineKind::IRQ, id << ID_SHIFT);
}

} // namespace

uint64_t softirq_token(uint32_t vector) noexcept {
    return make_token(RoutineKind::SOFTIRQ, static_cast<uint64_t>(vector) << ID_SHIFT);
}

uint64_t irq_token(uint32_t irq, std::string_view name) noexcept {
    name = name.substr(0, sizeof(IrqSlot::name) - 1);
    uint32_t variant = 0;
    for (size_t step = 0; step < IRQ_SLOTS; ++step) {
        IrqSlot& slot = g_irqs[(irq + step) % IRQ_SLOTS];
        if (!slot.used.load(std::memory_order_acquire)) {
            slot.irq = irq;
            slot.variant = variant;
            std::memcpy(slot.name, name.data(), name.size());  // the rest is already zero
            slot.used.store(true, std::memory_order_release);
            return irq_slot_token(irq, variant);
        }
        if (slot.irq != irq) continue;
        if (name == slot.name) return irq_slot_token(irq, slot.variant);
        ++variant;
    }
    return irq_slot_token(OTHER_IRQ, 0);
}

void append_routine_names(std::vector<DriverSymbolResolver::DriverEntry>& table) {
    const auto add = [&table](uint64_t token, std::string name) {
        table.push_back({token, std::move(name)});
        table.push_back({token + 1, std::string()});
    };
    for (uint32_t i = 0; i < SOFTIRQ_NAMES.size(); ++i) add(softirq_token(i), std::string("softirq/") + SOFTIRQ_NAMES[i]);
    for (const IrqSlot& slot : g_irqs) {
        if (!slot.used.load(std::memory_order_acquire)) continue;
        add(irq_slot_token(slot.irq, slot.variant), "irq/" + std::to_string(slot.irq) + " " + std::string(linux_impl::CleanName(slot.name).view()));
    }
    add(irq_slot_token(OTHER_IRQ, 0), "irq/other");
    std::sort(table.begin(), table.end(),
              [](const auto& a, const auto& b) { return a.base_address > b.base_address; });
}

} // namespace stuttometer::linux_port
