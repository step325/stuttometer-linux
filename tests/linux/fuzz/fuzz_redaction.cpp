// --redact (redaction_utils.hpp with src/linux/redaction_*.cpp).
//
// Input: one byte that picks the user name, then the text. Property: when the user name is a
// component of an absolute path in the text, it is not a path component in the output.
#include "fuzz_common.hpp"
#include "stuttometer/internal/redaction_utils.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace {

// One name under the four characters that upstream needs to replace a name anywhere.
constexpr std::array<std::string_view, 4> USERS{"bob", "alice", "dev-01", "maria_r"};

bool is_separator(char c) { return c == '/' || c == '\\'; }
bool is_name_byte(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-' || c == '$'; }

// "alice" ends a component before a separator, blank or punctuation; "alice.txt" is another
// name, also when what follows the dot was replaced ("alice.[PATH_REDACTED]" was "alice.Z:/").
bool ends_component(std::string_view text, size_t end) {
    if (end == text.size()) return true;
    if (text.substr(end).starts_with(".[PATH_REDACTED]")) return false;
    if (text[end] == '.') return end + 1 == text.size() || !is_name_byte(text[end + 1]);
    return !is_name_byte(text[end]);
}

// Position of user as a whole component, or npos.
size_t find_component(std::string_view text, std::string_view user) {
    for (size_t at = text.find(user, 1); at != std::string_view::npos; at = text.find(user, at + 1)) {
        if (is_separator(text[at - 1]) && ends_component(text, at + user.size())) return at;
    }
    return std::string_view::npos;
}

// The real host name differs on every machine, so the Linux part is also called directly.
void check_host_name(std::string_view text, std::string_view user) {
    constexpr std::string_view HOST = "gamebox";
    const auto is_alnum = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
    const std::string out = stuttometer::linux_impl::mark_sensitive_text(text, user, HOST);
    for (size_t at = out.find(HOST); at != std::string::npos; at = out.find(HOST, at + 1)) {
        const size_t end = at + HOST.size();
        const bool inside_word = (at > 0 && is_alnum(out[at - 1])) || (end < out.size() && is_alnum(out[end]));
        FUZZ_CHECK(inside_word);
    }
    // With the name inside the kernel release, only the absence of errors is checked.
    (void)stuttometer::linux_impl::mark_sensitive_text(text, user, HOST, {"7.3-gamebox-1", {"arch"}});
    for (const std::string& id : stuttometer::linux_impl::parse_os_ids(text)) FUZZ_CHECK(!id.empty());
}

size_t count_of(std::string_view text, std::string_view needle) {
    size_t total = 0;
    for (size_t at = text.find(needle); at != std::string_view::npos; at = text.find(needle, at + 1)) ++total;
    return total;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size == 0) return 0;
    const std::string_view user = USERS[data[0] % USERS.size()];
    const std::string_view text = stt_fuzz::as_text(data + 1, size - 1);
    const std::string out = stuttometer::redact_paths_and_usernames_in_text_with_user(text, user);

    if (find_component(out, user) != std::string_view::npos) {
        std::fprintf(stderr, "user:   %.*s\ninput:  %.*s\noutput: %s\n", static_cast<int>(user.size()), user.data(),
                     static_cast<int>(text.size()), text.data(), out.c_str());
        FUZZ_CHECK(!"the user name is still a path component");
    }
    // The "C:" that the Linux part inserts for the shared scanner must not survive.
    FUZZ_CHECK(count_of(out, "C:") <= count_of(text, "C:"));
    check_host_name(text, user);
    return 0;
}
