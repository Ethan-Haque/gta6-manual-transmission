#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace pattern {

// One byte per element; nullopt is a "??" wildcard.
using Pattern = std::vector<std::optional<std::uint8_t>>;

// "48 8B ?? 05" -> pattern. Returns nullopt on malformed input or an empty pattern.
std::optional<Pattern> parse(std::string_view text);

struct Matches {
    std::size_t count{};   // total matches, capped at max_count
    std::size_t first{};   // offset of the first match when count > 0
};

Matches find(std::span<const std::uint8_t> data, const Pattern& pattern, std::size_t max_count = 2);

} // namespace pattern
