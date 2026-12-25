#include "core/pattern.hpp"

#include <cctype>

namespace pattern {
namespace {
int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}
} // namespace

std::optional<Pattern> parse(std::string_view text) {
    Pattern result;
    std::size_t i = 0;
    while (i < text.size()) {
        if (std::isspace(static_cast<unsigned char>(text[i]))) { ++i; continue; }
        if (text[i] == '?') {
            result.emplace_back(std::nullopt);
            i += (i + 1 < text.size() && text[i + 1] == '?') ? 2 : 1;
            continue;
        }
        if (i + 1 >= text.size()) return std::nullopt;
        const int high = hex_digit(text[i]);
        const int low = hex_digit(text[i + 1]);
        if (high < 0 || low < 0) return std::nullopt;
        result.emplace_back(static_cast<std::uint8_t>(high << 4 | low));
        i += 2;
    }
    if (result.empty()) return std::nullopt;
    return result;
}

Matches find(std::span<const std::uint8_t> data, const Pattern& pattern, std::size_t max_count) {
    Matches matches;
    if (pattern.empty() || data.size() < pattern.size()) return matches;
    const std::size_t last = data.size() - pattern.size();
    for (std::size_t i = 0; i <= last; ++i) {
        bool hit = true;
        for (std::size_t j = 0; j < pattern.size(); ++j) {
            if (pattern[j] && data[i + j] != *pattern[j]) { hit = false; break; }
        }
        if (!hit) continue;
        if (matches.count == 0) matches.first = i;
        if (++matches.count >= max_count) break;
    }
    return matches;
}

} // namespace pattern
