// UTF-8 conversions. On Linux wchar_t holds one code point (32 bit); invalid input
// becomes U+FFFD, as the Win32 converters do.
#include "linux/platform_internal.hpp"

#include <algorithm>

namespace stuttometer {

namespace {

constexpr char32_t REPLACEMENT = 0xFFFD;

bool is_scalar_value(char32_t cp) noexcept {
    return cp <= 0x10FFFF && (cp < 0xD800 || cp > 0xDFFF);
}

// Decodes the sequence starting at pos and advances past it (one byte on error).
char32_t decode_utf8(std::string_view bytes, size_t& pos) noexcept {
    const auto lead = static_cast<unsigned char>(bytes[pos++]);
    if (lead < 0x80) return lead;

    const size_t extra = (lead >= 0xC2 && lead <= 0xDF) ? 1
                       : (lead >= 0xE0 && lead <= 0xEF) ? 2
                       : (lead >= 0xF0 && lead <= 0xF4) ? 3 : 0;
    if (extra == 0 || bytes.size() - pos < extra) return REPLACEMENT;

    char32_t cp = lead & (0x3FU >> extra);
    for (size_t i = 0; i < extra; ++i) {
        const auto next = static_cast<unsigned char>(bytes[pos + i]);
        if ((next & 0xC0) != 0x80) return REPLACEMENT;
        cp = (cp << 6) | (next & 0x3FU);
    }
    const char32_t minimum = extra == 1 ? 0x80 : (extra == 2 ? 0x800 : 0x10000);
    if (cp < minimum || !is_scalar_value(cp)) return REPLACEMENT;
    pos += extra;
    return cp;
}

struct EncodedChar {
    char bytes[4];
    size_t size;
};

EncodedChar encode_utf8(char32_t cp) noexcept {
    if (!is_scalar_value(cp)) cp = REPLACEMENT;
    if (cp < 0x80) return {{static_cast<char>(cp)}, 1};
    const int extra = cp < 0x800 ? 1 : (cp < 0x10000 ? 2 : 3);
    const unsigned lead_bits = (0xF00U >> (extra + 1)) & 0xFFU;
    EncodedChar out{{static_cast<char>(lead_bits | (cp >> (6 * extra)))}, 1};
    for (int shift = 6 * (extra - 1); shift >= 0; shift -= 6) {
        out.bytes[out.size++] = static_cast<char>(0x80U | ((cp >> shift) & 0x3FU));
    }
    return out;
}

void append_utf8(std::string& out, char32_t cp) {
    const EncodedChar encoded = encode_utf8(cp);
    out.append(encoded.bytes, encoded.size);
}

// C0, DEL and C1: a terminal may act on them.
bool is_control(char32_t cp) noexcept {
    return cp < 0x20 || (cp >= 0x7F && cp <= 0x9F);
}

} // namespace

std::string utf16_to_utf8(std::wstring_view wstr) {
    std::string out;
    out.reserve(wstr.size());
    for (const wchar_t ch : wstr) {
        append_utf8(out, static_cast<char32_t>(ch));
    }
    return out;
}

std::wstring utf8_to_utf16(std::string_view str) {
    std::wstring out;
    out.reserve(str.size());
    for (size_t pos = 0; pos < str.size();) {
        out.push_back(static_cast<wchar_t>(decode_utf8(str, pos)));
    }
    return out;
}

namespace linux_impl {

std::string sanitize_utf8(std::string_view bytes) {
    std::string out;
    out.reserve(bytes.size());
    for (size_t pos = 0; pos < bytes.size();) {
        append_utf8(out, decode_utf8(bytes, pos));
    }
    return out;
}

CleanName::CleanName(std::string_view raw) noexcept {
    for (size_t pos = 0; pos < raw.size();) {
        const char32_t cp = decode_utf8(raw, pos);
        if (is_control(cp)) continue;
        const EncodedChar encoded = encode_utf8(cp);
        if (encoded.size > MAX_BYTES - size_) return;
        std::copy_n(encoded.bytes, encoded.size, bytes_ + size_);
        size_ += encoded.size;
    }
}

} // namespace linux_impl
} // namespace stuttometer
