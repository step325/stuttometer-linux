// UTF-8 repair and conversions (src/linux/encoding_linux.cpp) and the terminal filter
// (src/linux/terminal_filter.cpp) on arbitrary bytes.
#include "fuzz_common.hpp"
#include "linux/platform_internal.hpp"
#include "linux/terminal_filter.hpp"

#include <cstring>

using namespace stuttometer;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    const std::string_view bytes = stt_fuzz::as_text(data, size);

    const std::string clean = linux_impl::sanitize_utf8(bytes);
    FUZZ_CHECK(stt_fuzz::is_valid_utf8(clean));
    FUZZ_CHECK(clean.size() <= 3 * bytes.size());  // U+FFFD takes three bytes
    FUZZ_CHECK(linux_impl::sanitize_utf8(clean) == clean);
    if (stt_fuzz::is_valid_utf8(std::string(bytes))) FUZZ_CHECK(clean == bytes);

    const std::wstring wide = utf8_to_utf16(bytes);
    FUZZ_CHECK(wide.size() <= bytes.size());
    FUZZ_CHECK(utf16_to_utf8(wide) == clean);

    // The name has a fixed buffer: the longest result must fit and end on a whole character.
    const linux_impl::CleanName name(bytes);
    FUZZ_CHECK(name.view().size() <= linux_impl::CleanName::MAX_BYTES);
    FUZZ_CHECK(stt_fuzz::is_valid_utf8(std::string(name.view())) && !stt_fuzz::has_control(name.view(), ""));

    // Any 32-bit value, surrogates and out of range ones included.
    std::wstring units(size / sizeof(wchar_t), L'\0');
    if (!units.empty()) std::memcpy(units.data(), data, units.size() * sizeof(wchar_t));
    FUZZ_CHECK(stt_fuzz::is_valid_utf8(utf16_to_utf8(units)));

    const std::string printed = linux_port::without_control_characters(bytes);
    FUZZ_CHECK(printed.size() <= bytes.size() && !stt_fuzz::has_control(printed, "\n\t"));
    FUZZ_CHECK(linux_port::without_control_characters(printed) == printed);
    return 0;
}
