// Nearest existing test: test_flight_recorder (DriverSymbolResolver table lookup and
// span cap). Its live part enumerates drivers through Win32, so the /proc parsing
// needs its own binary.
#include "test_common.hpp"
#include "linux/platform_internal.hpp"
#include "linux/capture/routine_names.hpp"

namespace li = stuttometer::linux_impl;
using stuttometer::DriverSymbolResolver;

static std::vector<DriverSymbolResolver::DriverEntry> parse(const char* modules, const char* kallsyms) {
    std::istringstream m(modules);
    std::istringstream k(kallsyms);
    auto table = li::parse_kernel_modules(m, k);
    for (size_t i = 1; i < table.size(); ++i) {
        STUTTO_ASSERT(table[i - 1].base_address > table[i].base_address);
    }
    return table;
}

static std::string lookup(const std::vector<DriverSymbolResolver::DriverEntry>& t, uint64_t a) {
    return DriverSymbolResolver::resolve_driver_name_in_table(a, t);
}

static void test_privileged_tables() {
    const auto table = parse(
        "nvidia 4096 0 - Live 0xffffffffc0000000 (POE)\n"
        "snd_pcm 8192 1 nvidia, Live 0xffffffffc0001000\n"
        "btusb 4096 0 - Live 0xffffffffc0100000\n"
        "broken line\n",
        "0000000000000000 A fixed_percpu_data\n"
        "ffffffff81000000 T _text\n"
        "ffffffff81000000 T _stext\n"
        "ffffffff81000040 T do_one\n"
        "ffffffff82000000 T _etext\n");

    STUTTO_ASSERT(lookup(table, 0xffffffff81000040ULL) == "vmlinux");
    STUTTO_ASSERT(lookup(table, 0xffffffff82000000ULL).empty());     // past _etext
    STUTTO_ASSERT(lookup(table, 0xffffffffc0000fffULL) == "nvidia");
    STUTTO_ASSERT(lookup(table, 0xffffffffc0001000ULL) == "snd_pcm"); // adjacent modules
    STUTTO_ASSERT(lookup(table, 0xffffffffc0003000ULL).empty());      // gap after snd_pcm
    STUTTO_ASSERT(lookup(table, 0xffffffffc0100010ULL) == "btusb");
    STUTTO_ASSERT(lookup(table, 0xffffffffc0101000ULL).empty());
}

static void test_hidden_addresses() {
    STUTTO_ASSERT(parse("nvidia 4096 0 - Live 0x0000000000000000\n",
                        "0000000000000000 T _text\n0000000000000000 T _etext\n").empty());
    STUTTO_ASSERT(parse("", "").empty());

    DriverSymbolResolver resolver;  // must not fail on the real /proc, privileged or not
    STUTTO_ASSERT(resolver.resolve_driver_name(0x1ULL) == "unknown_kernel_address");
}

// Tokens stand in for routine addresses in DPC and ISR records.
static void test_routine_tokens() {
    namespace lp = stuttometer::linux_port;
    const uint64_t net_rx = lp::softirq_token(3);
    const uint64_t nvidia = lp::irq_token(129, "nvidia");
    const uint64_t next = lp::irq_token(130, "xhci_hcd");
    const uint64_t shared = lp::irq_token(129, "i801_smbus");  // same line, other handler
    STUTTO_ASSERT(lp::irq_token(129, "nvidia") == nvidia && shared != nvidia && next != nvidia);
    const uint64_t odd = lp::irq_token(7, "a\x1b[1m\xff\xc2\x9b" "b");
    for (const uint64_t token : {net_rx, nvidia, next, shared, odd}) {
        STUTTO_ASSERT((token >> 48) == 0x5354);  // never a kernel address
    }

    DriverSymbolResolver resolver;
    STUTTO_ASSERT(resolver.resolve_driver_name(net_rx) == "softirq/NET_RX");
    STUTTO_ASSERT(resolver.resolve_driver_name(nvidia) == "irq/129 nvidia");
    STUTTO_ASSERT(resolver.resolve_driver_name(next) == "irq/130 xhci_hcd");
    STUTTO_ASSERT(resolver.resolve_driver_name(shared) == "irq/129 i801_smbus");
    STUTTO_ASSERT(resolver.resolve_driver_name(odd) == "irq/7 a[1m\xEF\xBF\xBD" "b");

    const auto table = li::load_kernel_modules();
    STUTTO_ASSERT(lookup(table, net_rx + 1).empty());
    STUTTO_ASSERT(lookup(table, lp::softirq_token(99)).empty());

    // More handlers than slots: still a printable name, never a wrong one.
    uint64_t last = 0;
    for (uint32_t irq = 1000; irq < 1600; ++irq) last = lp::irq_token(irq, "many");
    STUTTO_ASSERT(lookup(li::load_kernel_modules(), last) == "irq/other");
}

int main() {
    std::cout << "=== Stuttometer Linux kernel symbol tests ===\n";
    try {
        test_privileged_tables();
        test_hidden_addresses();
        test_routine_tokens();
    } catch (const std::exception& e) {
        std::cerr << "[FATAL ERROR] " << e.what() << "\n";
        return 1;
    }
    std::cout << "All tests PASSED.\n";
    return 0;
}
