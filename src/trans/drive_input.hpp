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
    bool keys{};           // the game read the pedals as keys, past the pedal routing
    float key_drive{};     // the throttle meant for the engine then, see key_drive()
    bool hold{};           // with free_roll: stand still all the same, see RestHold
    bool parked{};         // the handbrake is on, see handbrake.hpp
    bool pulled{};         // the player holds the handbrake button
    bool own_button{};     // and it is not the game's: the game does not pull with it
};

// The game parks a car whose throttle is exactly zero, and engages reverse (and its lights) only
// on a negative throttle. A touch too small to drive the car tells it otherwise.
constexpr float kThrottleTouch = 1e-3f;

// The value does not tell whose handbrake it is: the game's parking brake was 0 to 0.98 in recordings, by slope, and the
// player's own 0.285 in one car. That is too weak for a gearbox that stays in gear: first gear pulls through it. So the
// button tells, and the brake then holds in full.
constexpr float kHoldHandbrake = 0.2f; // enough where RestHold holds

// Below this a pedal counts as released.
constexpr float kPedalReleased = 0.05f;

// Pedals that are keys reach the game unrouted, so the rules of route_pedals that keep the throttle from the engine
// are applied here: at a standstill the brake wins, except for a burnout.
inline float key_drive(float throttle, float brake, bool standstill, bool allow_burnout) {
    return standstill && brake >= kPedalReleased && !allow_burnout ? 0.0f : throttle;
}

inline DriveInput apply_intent(DriveInput input, const DriveIntent& intent) {
    const bool pulled = intent.pulled && (intent.own_button || input.handbrake > 0.0f); // the game's not when the game has taken the controls away
    // The game takes the brake key for "reverse" once the car stands. Here it only ever brakes, and the throttle
    // key drives in the selected direction, never more than the game let through.
    if (intent.keys && intent.pedals_known) {
        const float passed = std::max({input.throttle, -input.throttle, input.brake});
        const float drive = std::max(std::min(passed, intent.key_drive), 0.0f);
        input.throttle = intent.reverse ? -drive : drive;
        input.brake = intent.player_brake >= kPedalReleased ? intent.player_brake : 0.0f;
    }
    // The game turns the drive pedal into a brake while the car rolls the other way. The engine gets
    // the player's throttle in the selected direction, never more than the game let through.
    if (!intent.keys && intent.free_roll && intent.pedals_known && intent.player_brake < kPedalReleased) {
        const float passed = std::max({input.throttle, -input.throttle, input.brake});
        const float drive = std::max(std::min(passed, intent.player_throttle), 0.0f);
        input.throttle = intent.reverse ? -drive : drive;
        input.brake = 0.0f;
    }
    input.brake = std::max(input.brake, std::min(intent.hold_brake, 1.0f));
    if (intent.free_roll && input.brake <= 0.0f)
        input.handbrake = intent.hold ? kHoldHandbrake : 0.0f;
    if (input.throttle == 0.0f && input.brake <= 0.0f) {
        if (intent.reverse) input.throttle = -kThrottleTouch;
        else if (intent.free_roll) input.throttle = kThrottleTouch;
    }
    if (intent.parked || pulled) input.handbrake = 1.0f;
    return input;
}

} // namespace trans
