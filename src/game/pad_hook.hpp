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

// Set every frame by the mod. While routing is off the game gets the pad unchanged.
void set_routing(bool active, const trans::PedalContext& context, std::uint16_t hidden_xinput_buttons,
                 bool hide_left_trigger, bool hide_right_trigger) noexcept;
// True when the last routed reading asked for the handbrake (stopped and braking).
[[nodiscard]] bool wants_handbrake() noexcept;

} // namespace pad_hook
