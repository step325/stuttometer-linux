#include "linux/launcher/vdf.hpp"

#include <algorithm>

namespace stuttometer::launcher {

namespace {

enum class TokenKind { TEXT, OPEN, CLOSE, END, BAD };

bool is_blank(char c) noexcept { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

class Tokenizer {
public:
    explicit Tokenizer(std::string_view text) : text_(text) {}

    TokenKind next(std::string& token) {
        skip_blanks();
        token.clear();
        if (at_ == text_.size()) return TokenKind::END;
        const char first = text_[at_];
        if (first == '{' || first == '}') {
            ++at_;
            return first == '{' ? TokenKind::OPEN : TokenKind::CLOSE;
        }
        return first == '"' ? read_quoted(token) : read_word(token);
    }

private:
    void skip_blanks() {
        while (at_ < text_.size()) {
            if (is_blank(text_[at_])) {
                ++at_;
            } else if (text_.substr(at_, 2) == "//") {
                at_ = std::min(text_.find('\n', at_), text_.size());
            } else {
                return;
            }
        }
    }

    TokenKind read_quoted(std::string& token) {
        for (++at_; at_ < text_.size(); ++at_) {
            char c = text_[at_];
            if (c == '"') {
                ++at_;
                return TokenKind::TEXT;
            }
            if (c == '\\') {
                if (++at_ == text_.size()) return TokenKind::BAD;
                c = text_[at_] == 'n' ? '\n' : text_[at_] == 't' ? '\t' : text_[at_];
            }
            if (c == '\0' || token.size() == MAX_VDF_TOKEN) return TokenKind::BAD;
            token += c;
        }
        return TokenKind::BAD;
    }

    TokenKind read_word(std::string& token) {
        for (; at_ < text_.size(); ++at_) {
            const char c = text_[at_];
            if (is_blank(c) || c == '"' || c == '{' || c == '}') break;
            if (c == '\0' || token.size() == MAX_VDF_TOKEN) return TokenKind::BAD;
            token += c;
        }
        return TokenKind::TEXT;
    }

    std::string_view text_;
    size_t at_{0};
};

bool equals_without_case(std::string_view a, std::string_view b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return lower(x) == lower(y); });
}

} // namespace

std::optional<int> VdfDocument::find(int parent, std::string_view key, bool is_section) const {
    const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const VdfEntry& entry) {
        return entry.parent == parent && entry.is_section == is_section && equals_without_case(entry.key, key);
    });
    if (found == entries_.end()) return std::nullopt;
    return static_cast<int>(found - entries_.begin());
}

std::optional<int> VdfDocument::find_section(int parent, std::string_view key) const { return find(parent, key, true); }

std::optional<std::string> VdfDocument::find_value(int parent, std::string_view key) const {
    const auto index = find(parent, key, false);
    if (!index) return std::nullopt;
    return entries_[static_cast<size_t>(*index)].value;
}

std::optional<VdfDocument> parse_vdf(std::string_view text) {
    Tokenizer tokens(text);
    std::vector<VdfEntry> entries;
    std::vector<int> open{-1};
    std::string token;
    while (true) {
        const TokenKind kind = tokens.next(token);
        if (kind == TokenKind::END && open.size() == 1) return VdfDocument(std::move(entries));
        if (kind == TokenKind::CLOSE && open.size() > 1) {
            open.pop_back();
            continue;
        }
        if (kind != TokenKind::TEXT || entries.size() == MAX_VDF_ENTRIES) return std::nullopt;

        VdfEntry entry{.parent = open.back(), .is_section = false, .key = token, .value = {}};
        const TokenKind after = tokens.next(token);
        if (after == TokenKind::OPEN) {
            if (open.size() > MAX_VDF_DEPTH) return std::nullopt;
            entry.is_section = true;
            open.push_back(static_cast<int>(entries.size()));
        } else if (after == TokenKind::TEXT) {
            entry.value = token;
        } else {
            return std::nullopt;
        }
        entries.push_back(std::move(entry));
    }
}

} // namespace stuttometer::launcher
