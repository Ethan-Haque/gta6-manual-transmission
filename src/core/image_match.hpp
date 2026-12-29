#pragma once

#include <cstdint>

// Pure logic, unit tested.
namespace memory {

// Whether a mapped program with this header is the game. Tequila's native mode puts sections of its own behind the game's, so the
// image may be larger than the game's file says. It shows the file's size only while it loads the mods.
constexpr bool is_game_image(std::uint32_t timestamp, std::uint32_t size, std::uint32_t game_timestamp, std::uint32_t game_size) {
    constexpr std::uint32_t kMostAdded = 16u << 20;
    return timestamp == game_timestamp && size >= game_size && size - game_size <= kMostAdded;
}

} // namespace memory
