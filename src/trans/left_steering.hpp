#pragma once

#include <cmath>

// The steering of a car whose driver gets out. The game goes on to steer it: up to full lock while they climb out, and on after
// that (recorded). Pure logic, unit tested.
namespace trans {

// What the game tells the car at this moment.
struct GameDrives {
    float throttle{}, brake{}, handbrake{};
    float steer{}, stick{}; // how far the wheels turn, and the player's stick or keys behind it
};

// Whether the driver is climbing out of a rolling car. The game counts them as sitting in it for about 1.5 s more, but takes the
// pedals away and pulls the handbrake at once. Without a player at the controls it gives the steering in place of the stick, too.
class ClimbingOut {
public:
    // `pulled`: the player holds the handbrake button.
    bool update(const GameDrives& game, bool pulled, float speed) {
        const bool away = game.throttle == 0.0f && game.brake == 0.0f && game.handbrake > kHeld && !pulled && game.steer == game.stick;
        return on_ = away && (on_ || std::fabs(speed) > kRolls);
    }
    void reset() noexcept { on_ = false; }

private:
    static constexpr float kHeld = 0.2f;  // on flat ground a car that only stands gets 0.03 at most
    static constexpr float kRolls = 0.3f; // m/s; one that stands is held on a slope in the same way
    bool on_{};
};

// Nobody holds the wheel: it runs back to straight, whatever the game goes on to steer.
class LeftSteering {
public:
    // The steering to use. `game` is what the game asks for.
    float update(float game, bool straighten, float dt) {
        if (!straighten) steer_ = std::isfinite(game) ? game : 0.0f;
        else if (dt > 0.0f) steer_ *= std::exp(-dt / kReturn);
        return steer_;
    }

private:
    static constexpr float kReturn = 0.15f; // seconds; the game lets go of a turn about as fast (recorded)
    float steer_{};
};

} // namespace trans
