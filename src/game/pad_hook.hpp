#pragma once

#include "trans/pedals.hpp"

#include <cstdint>

// Under VODKA the game reads every controller - and the keyboard, which the runner turns into
// a virtual pad - through GameInput. This hooks IGameInputReading::GetGamepadState so the mod
// can see what the player pressed and change what the game gets: the pedals are routed for
// the manual box, and the buttons the mod uses are hidden from the game.
// Approach and addresses (Scarlett 1.0.2.1) adapted from GTA6Master's pad_filter.cpp (MIT).
namespace pad_hook {

// What the player pressed, before any change. Button bits are XINPUT_GAMEPAD_* masks.
struct RawPad {
    std::uint16_t buttons{};
    float left_trigger{};
    float right_trigger{};
    bool present{};       // the game read a pad within the last second
};

// Call repeatedly (it probes every 2 s) until it returns true.
bool install(std::uintptr_t image_base, std::uint32_t getter_rva, std::uint32_t global_rva);
[[nodiscard]] bool installed() noexcept;
bool uninstall();

RawPad latest() noexcept;

// Drives the controller's motors (0..1) through the game's own GameInput; XInput does not reach them under VODKA.
// The game's own rumble goes on: the stronger one wins. Refresh it: it ends after half a second without a call.
// False if it is not possible.
bool set_rumble(float low, float high) noexcept;

// Set every frame by the mod. While routing is off, or the game is in a menu, it gets the pad unchanged.
void set_routing(bool active, const trans::PedalContext& context, std::uint16_t hidden_xinput_buttons,
                 bool hide_left_trigger, bool hide_right_trigger) noexcept;
// Buttons the in-game menu uses, also hidden from the game.
void set_captured(std::uint16_t xinput_buttons) noexcept;
// Replaces the player's pedals while active (the engine test works the throttle itself).
void set_override(bool active, float throttle) noexcept;
// True when the last routed reading asked for the handbrake (stopped and braking).
[[nodiscard]] // The throttle comes from a key: ease it in and out like a foot, so it can be modulated.
void set_key_throttle(bool held) noexcept;
bool wants_handbrake() noexcept;
// The player's brake while it is kept from the game (which would reverse on it), otherwise 0.
// The pedals as the player presses them, before routing (key throttle eased).
float player_throttle() noexcept;
float player_brake() noexcept;
float held_brake() noexcept;

} // namespace pad_hook
