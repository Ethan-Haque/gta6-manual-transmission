#pragma once

// Decides what throttle and brake the game is given, from what the player pressed and the
// manual gearbox state. Pure logic, unit tested. GTA's own rules are: the throttle drives
// forward, and the brake brakes, then reverses once the car is stopped. A manual box needs:
//   - no drive in neutral, with the clutch in, or with the engine stalled
//   - the brake never reverses: at a standstill it becomes the handbrake and holds the car
//   - reverse only in R, where the throttle drives backwards
namespace trans {

struct Pedals {
    float throttle{}; // 0..1, game: forward drive
    float brake{};    // 0..1, game: brake, and reverse once stopped
};

struct PedalContext {
    int gear{};          // -1 R, 0 N, 1.. forward (as in Gearbox)
    float engagement{};  // clutch engagement 0..1 (0 in neutral)
    bool stalled{};
    float speed{};       // m/s, magnitude
    float forward{};     // m/s, signed: negative while the car moves backwards
    bool allow_burnout{}; // throttle and brake together at a standstill both reach the game
    bool free_roll{};    // no parking brake, and physics_hook corrects the engine's throttle
    bool free_engine{};  // the clutch is really open: the throttle only revs the engine
    bool free_revs{};    // and it does so without the game getting it
    bool at_rest{};      // the car is held still, see RestHold
};

struct RoutedPedals {
    Pedals game;
    bool handbrake{};    // hold the car with the handbrake instead of the brake
};

constexpr float kStandstillSpeed = 1.0f; // m/s

// The game lights the reversing lamps on its reverse pedal, not on the gear: a light touch while R
// is selected and no pedal is pressed.
constexpr float kReverseTouch = 0.1f;

// Rolling forwards faster than this the game takes its reverse pedal for the brake: no touch then.
constexpr float kReverseTouchSpeed = 0.3f; // m/s

RoutedPedals route_pedals(const Pedals& player, const PedalContext& context);

} // namespace trans
