#pragma once

#include <cstdint>

// Tells a paused game from a slow frame. Pure logic, unit tested.
namespace game_state {

struct Activity {
    bool stepped{};                  // physics ran at least once
    std::uint64_t ms_since_step{};
    std::uint32_t ticks_since_step{}; // script updates since then
};

constexpr std::uint64_t kPauseMs = 120;
constexpr std::uint32_t kPauseTicks = 4;
constexpr std::uint64_t kLoadingMs = 1000;

// In the pause menu the physics stand still while scripts go on. In a frame hitch both stop.
// A long stop of everything is a loading screen.
constexpr bool is_paused(const Activity& a) {
    if (!a.stepped || a.ms_since_step >= kLoadingMs) return true;
    return a.ms_since_step >= kPauseMs && a.ticks_since_step >= kPauseTicks;
}

} // namespace game_state
