#pragma once

#include <algorithm>

// What the vehicle simulation is told the driver does. Pure logic, unit tested.
namespace trans {

struct DriveInput {
    float throttle{}; // negative drives backwards
    float brake{};
    float handbrake{}; // also the game's automatic parking brake, at a fraction of full travel
};

struct DriveIntent {
    bool free_roll{};    // no automatic parking brake
    bool reverse{};      // R is selected
    float hold_brake{};  // brake at least this hard
    bool pedals_known{};   // the two below are what the player really presses
    float player_throttle{};
    float player_brake{};
};

// The game parks a car whose throttle is exactly zero, and engages reverse (and its lights) only
// on a negative throttle. A touch too small to drive the car tells it otherwise.
constexpr float kThrottleTouch = 1e-3f;

// The parking brake was 0.12 to 0.36 in recordings, by slope; the player's own handbrake is full.
constexpr float kPlayerHandbrake = 0.9f;

// Below this a pedal counts as released.
constexpr float kPedalReleased = 0.05f;

inline DriveInput apply_intent(DriveInput input, const DriveIntent& intent) {
    // The game turns the drive pedal into a brake while the car rolls the other way. The engine gets
    // the player's throttle in the selected direction, never more than the game let through.
    if (intent.free_roll && intent.pedals_known && intent.player_brake < kPedalReleased) {
        const float passed = std::max({input.throttle, -input.throttle, input.brake});
        const float drive = std::max(std::min(passed, intent.player_throttle), 0.0f);
        input.throttle = intent.reverse ? -drive : drive;
        input.brake = 0.0f;
    }
    input.brake = std::max(input.brake, std::min(intent.hold_brake, 1.0f));
    if (intent.free_roll && input.brake <= 0.0f && input.handbrake < kPlayerHandbrake) input.handbrake = 0.0f;
    if (input.throttle == 0.0f && input.brake <= 0.0f) {
        if (intent.reverse) input.throttle = -kThrottleTouch;
        else if (intent.free_roll) input.throttle = kThrottleTouch;
    }
    return input;
}

} // namespace trans
