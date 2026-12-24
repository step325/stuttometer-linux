#pragma once

// Shared by the fuzz harnesses. Each harness defines LLVMFuzzerTestOneInput and is linked
// either with libFuzzer (run_fuzz.sh) or with replay_main.cpp (CTest, no fuzzer runtime).

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

// A broken property must stop the run in every build type, so assert() is not enough.
#define FUZZ_CHECK(expr) \
    do { \
        if (!(expr)) { \
            std::fprintf(stderr, "FUZZ_CHECK failed: %s (%s:%d)\n", #expr, __FILE__, __LINE__); \
            std::abort(); \
        } \
    } while (0)

namespace stt_fuzz {

inline std::string_view as_text(const uint8_t* data, size_t size) noexcept {
    return size == 0 ? std::string_view() : std::string_view(reinterpret_cast<const char*>(data), size);
}

// Removes and returns the part of text before delimiter, or all of it.
inline std::string_view take_until(std::string_view& text, char delimiter) noexcept {
    const size_t end = text.find(delimiter);
    const std::string_view head = text.substr(0, end);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    return head;
}

// C0 (except the allowed ones), DEL, and C1 in UTF-8: a terminal may act on them.
inline bool has_control(std::string_view text, std::string_view allowed) noexcept {
    for (size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        const auto next = i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : 0;
        if ((c < 0x20 && allowed.find(text[i]) == std::string_view::npos) || c == 0x7F) return true;
        if (c == 0xC2 && next >= 0x80 && next <= 0x9F) return true;
    }
    return false;
}

// The JSON writer is an independent judge: its strict mode throws on invalid UTF-8.
inline bool is_valid_utf8(const std::string& text) {
    try {
        return !nlohmann::json(text).dump().empty();
    } catch (const nlohmann::json::type_error&) {
        return false;
    }
}

} // namespace stt_fuzz
