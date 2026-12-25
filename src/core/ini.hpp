#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace ini {

// Section and key names are case-insensitive (stored lowercase). Values keep their case,
// with surrounding whitespace and trailing ';' or '#' comments removed.
class Document {
public:
    static Document parse(std::string_view text);

    [[nodiscard]] std::optional<std::string> get(std::string_view section, std::string_view key) const;
    [[nodiscard]] std::string get_or(std::string_view section, std::string_view key,
                                     std::string_view fallback) const;
    [[nodiscard]] int get_int(std::string_view section, std::string_view key, int fallback) const;
    [[nodiscard]] float get_float(std::string_view section, std::string_view key, float fallback) const;
    [[nodiscard]] bool get_bool(std::string_view section, std::string_view key, bool fallback) const;
    void set(std::string_view section, std::string_view key, std::string value);

private:
    std::map<std::string, std::map<std::string, std::string>> sections_;
};

// Accepts decimal or 0x-prefixed hex, with an optional leading '-'.
std::optional<long long> parse_integer(std::string_view text);
std::string lower(std::string_view text);
std::string_view trim(std::string_view text);

} // namespace ini
