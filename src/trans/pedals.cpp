#include "trans/pedals.hpp"

#include "trans/gearbox.hpp"

#include <algorithm>

namespace trans {

RoutedPedals route_pedals(const Pedals& player, const PedalContext& context) {
    RoutedPedals out;
    const float throttle = std::clamp(player.throttle, 0.0f, 1.0f);
    const float brake = std::clamp(player.brake, 0.0f, 1.0f);
    const float drive = context.stalled ? 0.0f : std::clamp(context.engagement, 0.0f, 1.0f);
    const bool standstill = context.speed < kStandstillSpeed;
    const bool braking = brake > 0.05f;

    // Any pedal wakes the car's body in the physics, and awake it creeps with its wheels locked. Standing with the
    // clutch open it needs none, not even the touch for the reversing lamps.
    if (context.free_engine && context.free_revs && !context.stalled && (context.at_rest || (standstill && braking))) {
        out.handbrake = braking;
        return out;
    }

    // physics_hook gives the simulation the player's throttle in the selected direction, whatever the
    // game makes of these pedals; they still drive its lights.
    if (context.free_roll && !braking) {
        const float pedal = throttle * drive;
        if (context.gear != kReverse) out.game.throttle = pedal;
        else out.game.brake = std::max(pedal, !context.stalled && context.forward <= kReverseTouchSpeed ? kReverseTouch : 0.0f);
        return out;
    }
    if (context.gear == kReverse) {
        // The game reverses on its brake input; while rolling backwards its throttle brakes.
        out.game.brake = throttle * drive;
        out.game.throttle = standstill ? 0.0f : brake;
    } else {
        out.game.throttle = throttle * drive;
        out.game.brake = standstill ? 0.0f : brake;
    }
    if (context.gear == kReverse && drive > 0.5f && !braking && context.forward <= kStandstillSpeed)
        out.game.brake = std::max(out.game.brake, kReverseTouch);
    // Rolling against the selected direction, the game would read the brake as "drive".
    if (context.gear == kReverse && context.forward > kStandstillSpeed) {
        out.game.brake = std::max(out.game.brake, brake);
        out.game.throttle = 0.0f;
        return out;
    }
    if (context.gear != kReverse && context.forward < -kStandstillSpeed && braking) {
        out.game.brake = 0.0f;
        out.handbrake = true;
        return out;
    }
    // Burnout: the driven wheels spin against the brake.
    if (context.allow_burnout && standstill && context.gear > 0 && !context.stalled && !context.free_engine &&
        brake > 0.5f && throttle > 0.5f) {
        out.game.brake = brake;
        return out;
    }
    // Stopped and braking: hold the car instead of letting the game start reversing.
    if (standstill && braking) {
        out.handbrake = true;
        if (context.gear == kReverse) out.game.brake = 0.0f;
        else if (!context.free_engine) out.game.throttle = 0.0f;
    }
    return out;
}

} // namespace trans
