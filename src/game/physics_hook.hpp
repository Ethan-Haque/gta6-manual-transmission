#pragma once

#include "core/memory.hpp"

#include <cstdint>

// GTA 6 simulates an engine with inertia and a slipping friction clutch, and its automatic box
// decides the clutch engagement in every physics step. Writing the clutch once per frame is
// therefore undone before it is used. This hooks the function that decides the engagement,
// right before the engine step, and lets the player open the clutch of their own car further.
// The same call also carries the real engine speed.
namespace physics_hook {

constexpr int kInputValues = 12;

struct Engine {
    bool live{};           // the game stepped this car's clutch a moment ago
    float rpm{};
    float idle_rpm{};
    float max_rpm{};
    float wheel_rpm{};     // engine speed the road speed asks for in the selected gear
    float clutch{};        // engagement the game goes on to use, after our limit
    float game_clutch{};   // what the game had decided
    int clutch_type{};
    int top_gear{};        // forward gears in this car's box, 0 when unknown
    float brake{};         // brake the simulation gets
    float inputs[kInputValues]{}; // the game's drive inputs before our change: throttle, brake, ...
    std::uint32_t steps{}; // physics steps seen for the player's cars
};

// After natives::initialize (it needs MinHook). False if the code is not as expected; the mod
// then works as it did without this hook.
bool install(const memory::Image& image);
[[nodiscard]] bool installed() noexcept;
// Before natives::shutdown. False means a call may still be in flight: keep the DLL loaded.
bool uninstall();

struct Control {
    std::uintptr_t component{}; // the player's drivetrain component, 0 for none
    std::uintptr_t vehicle{};   // the vehicle object it belongs to
    float engagement{1.0f};     // clutch: 0 open .. 1 closed
    bool direct_clutch{};       // true: exactly this engagement; false: at most this
    bool pedals_known{};        // the player's own pedals follow
    float player_throttle{};
    float player_brake{};
    bool reverse{};             // R is selected: engage it before the throttle is pressed
    bool free_roll{};           // no automatic parking brake: gravity moves the car
    float brake{};              // brake at least this hard, 0..1, without the game's reverse input
    bool hold_reverse{};        // hold reverse, whatever pedal the game sees
    int hold_gear{};            // forward gear to hold instead of shifting automatically, 0 for none
};
// Every tick. Expires after half a second without a refresh.
void set_control(const Control& control) noexcept;
Engine engine() noexcept;
[[nodiscard]] bool drive_input_installed() noexcept;

} // namespace physics_hook
