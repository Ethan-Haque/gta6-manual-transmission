#include "core/ini.hpp"

#include <cctype>
#include <charconv>
#include <cmath>

namespace ini {

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string_view trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return text;
}

std::optional<long long> parse_integer(std::string_view text) {
    text = trim(text);
    bool negative = false;
    if (!text.empty() && (text.front() == '-' || text.front() == '+')) {
        negative = text.front() == '-';
        text.remove_prefix(1);
    }
    int base = 10;
    if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        text.remove_prefix(2);
    }
    if (text.empty()) return std::nullopt;
    unsigned long long value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (error != std::errc{} || end != text.data() + text.size()) return std::nullopt;
    const auto signed_value = static_cast<long long>(value);
    return negative ? -signed_value : signed_value;
}

Document Document::parse(std::string_view text) {
    Document document;
    std::string section;
    while (!text.empty()) {
        const auto newline = text.find('\n');
        auto line = text.substr(0, newline);
        text = newline == std::string_view::npos ? std::string_view{} : text.substr(newline + 1);

        line = trim(line);
        if (line.empty() || line.front() == ';' || line.front() == '#') continue;
        if (line.front() == '[') {
            const auto close = line.find(']');
            if (close != std::string_view::npos) section = lower(trim(line.substr(1, close - 1)));
            continue;
        }
        const auto equals = line.find('=');
        if (equals == std::string_view::npos) continue;
        auto key = trim(line.substr(0, equals));
        auto value = trim(line.substr(equals + 1));
        // An inline comment must follow whitespace so values such as "#1" survive.
        for (std::size_t i = 1; i < value.size(); ++i) {
            if ((value[i] == ';' || value[i] == '#') &&
                std::isspace(static_cast<unsigned char>(value[i - 1]))) {
                value = value.substr(0, i);
                break;
            }
        }
        if (!key.empty()) document.sections_[section][lower(key)] = std::string(trim(value));
    }
    return document;
}

std::optional<std::string> Document::get(std::string_view section, std::string_view key) const {
    const auto s = sections_.find(lower(section));
    if (s == sections_.end()) return std::nullopt;
    const auto k = s->second.find(lower(key));
    if (k == s->second.end()) return std::nullopt;
    return k->second;
}

std::string Document::get_or(std::string_view section, std::string_view key,
                             std::string_view fallback) const {
    auto value = get(section, key);
    return value ? *value : std::string(fallback);
}

int Document::get_int(std::string_view section, std::string_view key, int fallback) const {
    const auto value = get(section, key);
    if (!value) return fallback;
    const auto parsed = parse_integer(*value);
    return parsed ? static_cast<int>(*parsed) : fallback;
}

float Document::get_float(std::string_view section, std::string_view key, float fallback) const {
    const auto value = get(section, key);
    if (!value) return fallback;
    std::string_view text = *value;
    if (text.starts_with('+')) text.remove_prefix(1);
    float parsed{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    return error == std::errc{} && end == text.data() + text.size() && std::isfinite(parsed) ? parsed : fallback;
}

bool Document::get_bool(std::string_view section, std::string_view key, bool fallback) const {
    const auto value = get(section, key);
    if (!value) return fallback;
    const auto v = lower(*value);
    if (v == "1" || v == "true" || v == "yes" || v == "on") return true;
    if (v == "0" || v == "false" || v == "no" || v == "off") return false;
    return fallback;
}

void Document::set(std::string_view section, std::string_view key, std::string value) {
    sections_[lower(section)][lower(key)] = std::move(value);
}

} // namespace ini
