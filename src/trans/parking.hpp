#pragma once

#include <algorithm>
#include <cmath>

// A car that nothing drives: left by the player, or standing with the clutch open. Pure logic, unit tested.
namespace trans {

// The car the player has left. In the mod's neutral the game's own gearbox is still in a forward gear, and it gets the car
// back like that. So the car is held once it has almost stopped, until somebody sits in it again.

// Out of the car the foot is off the clutch: in gear the engine stalls.
inline bool stalls_when_left(int gear, bool stalling, bool auto_clutch) { return gear != 0 && stalling && !auto_clutch; }

class ParkingBrake {
public:
    void leave(bool in_gear) {
        *this = ParkingBrake{};
        watching_ = true;
        slow_ = in_gear ? kSlowInGear : kSlow;
    }
    // Whether the handbrake has to be on.
    bool update(float speed, bool occupied) {
        if (occupied) *this = ParkingBrake{};
        else if (watching_ && std::isfinite(speed) && std::fabs(speed) < slow_) on_ = true; // rolling faster, it rolls out first
        return on_;
    }
    [[nodiscard]] bool watching() const noexcept { return watching_; }

private:
    static constexpr float kSlow = 1.0f, kSlowInGear = 3.0f; // m/s; the dead engine would drag on the car
    float slow_{kSlow};
    bool watching_{}, on_{};
};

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

// Until its physics goes to sleep a held car slips along by 0.1 m/s, for 1.6 s after a stop (recorded). So it is put to sleep as
// soon as the suspension has all but settled.
class Settle {
public:
    // Whether to put the car to sleep now. `speed` is 0 once it is.
    bool update(bool held, float speed, float dt) {
        speed = std::fabs(speed);
        if (!held || !(speed < kSettled)) calm_ = 0.0f; // also for NaN
        else calm_ += dt;
        return held && speed > 0.0f && calm_ >= kCalm;
    }

private:
    static constexpr float kSettled = 0.06f; // m/s
    static constexpr float kCalm = 0.1f;     // seconds, or the turning point of a bounce would do
    float calm_{};
};

// Brake pedal that slows a rolling car as its tyres would. None when it hardly moves, where it would only
// work against freed_wheel().
inline float rolling_brake(float speed) {
    constexpr float kFull = 0.015f, kNoneBelow = 0.5f, kFullFrom = 2.0f; // m/s
    return kFull * std::clamp((std::fabs(speed) - kNoneBelow) / (kFullFrom - kNoneBelow), 0.0f, 1.0f);
}

// Speed of a driven wheel that nothing holds, rad/s. The game leaves one that stands still at 0 until the car does 0.5 m/s, and
// the car slides on it; once it turns, it rolls properly at any speed. So a wheel that lags behind is set to the road's speed.
inline float freed_wheel(float wheel, float forward, float radius) {
    constexpr float kMoving = 0.03f, kOnItsOwn = 1.0f; // m/s
    const float road = std::fabs(forward);
    if (!(road >= kMoving && road < kOnItsOwn && radius > 0.1f)) return wheel;
    return std::fabs(wheel) * radius < 0.5f * road ? forward / radius : wheel;
}

} // namespace trans
