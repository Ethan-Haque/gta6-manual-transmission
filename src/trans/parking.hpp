#pragma once

#include <cmath>

// A car that nothing drives: left by the player, or standing with the clutch open. Its handbrake is in handbrake.hpp. Pure logic, unit tested.
namespace trans {

// Out of the car the foot is off the clutch: in gear the engine stalls.
inline bool stalls_when_left(int gear, bool stalling, bool auto_clutch) { return gear != 0 && stalling && !auto_clutch; }

// On gentle slopes the game does not let a car roll: once a pedal wakes it, it creeps at a steady speed (0.09 m/s on 2.9 %), and
// its position slips on top of that. So there it is held, until the slope is enough to really roll.
class RestHold {
public:
    // `slope` is the rise along the car, 0.02 for 2 %. Whether to hold the car.
    bool update(float speed, float slope, float engagement) {
        speed = std::fabs(speed);
        slope = std::fabs(slope);
        // False for NaN as well. A biting clutch wants to pull away.
        const bool may = engagement < kBites && speed < (on_ ? kPushed : kStill) && slope < (on_ ? kSteep : kFlat);
        return on_ = may;
    }
    void release() noexcept { on_ = false; }

private:
    static constexpr float kStill = 0.15f, kPushed = 0.4f; // m/s
    static constexpr float kFlat = 0.05f, kSteep = 0.06f;
    static constexpr float kBites = 0.05f;
    bool on_{};
};

// A standing car falls asleep in the physics after about a second, and neither the clutch nor the starter wakes it. Awake but slow it can even fall
// asleep in the middle of a stalling engine's lurch. The mod never puts it to sleep itself: every other time such a car lost its wheels for the first
// step awake, and dropped by 15 mm (recorded).
class Waker {
public:
    // Whether to wake the car now. `rests`: it is held, and nothing is to move it. `starting`: the starter turns its engine.
    bool update(bool rests, float speed, float engagement, bool starting) {
        const bool let_go = rested_ && !rests;
        rested_ = rests;
        return !rests && (let_go || (std::fabs(speed) < kSlow && (engagement >= kBites || starting)));
    }

private:
    static constexpr float kSlow = 1.0f;   // m/s
    static constexpr float kBites = 0.05f; // as for RestHold
    bool rested_{};
};

// Speed of a driven wheel that nothing holds, rad/s. The game leaves one that stands still at 0 until the car does 0.5 m/s, and
// the car slides on it; once it turns, it rolls properly at any speed. So a wheel that lags behind is set to the road's speed.
inline float freed_wheel(float wheel, float forward, float radius) {
    constexpr float kMoving = 0.03f, kOnItsOwn = 1.0f; // m/s
    const float road = std::fabs(forward);
    if (!(road >= kMoving && road < kOnItsOwn && radius > 0.1f)) return wheel;
    return std::fabs(wheel) * radius < 0.5f * road ? forward / radius : wheel;
}

} // namespace trans
