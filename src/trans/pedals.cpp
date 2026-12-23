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

    if (context.gear == kReverse) {
        // The game reverses on its brake input; while rolling backwards its throttle brakes.
        out.game.brake = throttle * drive;
        out.game.throttle = standstill ? 0.0f : brake;
    } else {
        out.game.throttle = throttle * drive;
        out.game.brake = standstill ? 0.0f : brake;
    }
    // Stopped and braking: hold the car instead of letting the game start reversing.
    if (standstill && braking) {
        out.handbrake = true;
        if (context.gear == kReverse) out.game.brake = 0.0f;
        else out.game.throttle = 0.0f;
    }
    return out;
}

} // namespace trans
