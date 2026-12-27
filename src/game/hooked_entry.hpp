#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

// Pure logic, unit tested.
namespace hooks {

// Whether `code` is the function that begins with `original`, but for a jump that somebody's hook put at its start: Darner
// hooks some of the game's functions before the mod is there. What the jump may have covered is not compared.
constexpr bool is_hooked_entry(std::span<const std::uint8_t> code, std::span<const std::uint8_t> original) {
    // A near jump, padded to whole instructions, or a far one with its address behind it.
    constexpr std::size_t kNear = 12, kFar = 14, kCompared = 4;
    if (code.size() < original.size() || original.size() < kFar + kCompared) return false;
    const bool near_jump = code[0] == 0xE9, far_jump = code[0] == 0xFF && code[1] == 0x25;
    if (!near_jump && !far_jump) return false;
    for (std::size_t i = near_jump ? kNear : kFar; i < original.size(); ++i) if (code[i] != original[i]) return false;
    return true;
}

} // namespace hooks
