#pragma once

#include <algorithm>
#include <cmath>

// How much of the clutch's torque the driven tyres can take. Pure logic, unit tested.
//
// The game's wheels weigh next to nothing: a clutch stronger than the tyres' grip has them at the engine's speed within
// 0.1 s, whatever the car does. The clutch then has nothing left to slip against, and turns round to push where it should
// brake (recorded: a downshift without gas from 14 to 18 m/s). A real clutch slips until the car itself has the speed.
// Force follows slip alike in all cars (recorded: 8 % is about 0.8 g in a supercar and 0.35 g in an old sedan, half of
// what each can do), so a limit on the slip is as hard on each of them as its tyres are good.
namespace trans {

class TyreGrip {
public:
    // The share of the torque to pass, 0..1. `excess`: how much faster (driving) or slower (braking) than the road the
    // tyres turn, `allowed`: how much they may, in the same unit.
    float update(float excess, float allowed, float dt) {
        if (!std::isfinite(excess + allowed + dt) || !(allowed > 0.0f)) return 1.0f;
        const float slip = std::clamp(excess / allowed, 0.0f, 3.0f);
        share_ += (1.0f - slip) * std::clamp(dt, 0.0f, 0.05f) / (slip > 1.0f ? kEase : kReturn);
        share_ = std::clamp(share_, kLeast, 1.0f);
        return share_ * std::clamp(2.0f - slip, 0.0f, 1.0f); // far over: nothing until they are back
    }
    void release() noexcept { share_ = kStart; }
    void trust() noexcept { share_ = 1.0f; } // the wheels turn as they should already

private:
    static constexpr float kEase = 0.04f, kReturn = 0.15f; // seconds
    static constexpr float kLeast = 0.05f;
    static constexpr float kStart = 0.5f; // or the first step already throws the wheels past the limit
    float share_{kStart};
};

// How much faster than the road gas may turn the driven wheels, in engine rpm, while the car is slow: enough for a chirp.
// Full gas or high revs are meant to spin them.
inline float power_spin(float idle_rpm, float max_rpm, float throttle, float rpm) {
    constexpr float kChirp = 0.3f; // of idle: about 0.7 m/s in a usual first gear
    constexpr float kSpin = 8.0f;  // the same with all the gas
    constexpr float kSpinFrom = 0.6f, kSpinFull = 0.95f; // of the gas, or of the revs
    const float asked = std::max(std::clamp(throttle, 0.0f, 1.0f), (rpm - idle_rpm) / (max_rpm - idle_rpm));
    const float eager = std::clamp((asked - kSpinFrom) / (kSpinFull - kSpinFrom), 0.0f, 1.0f);
    return idle_rpm * (kChirp + kSpin * eager * eager);
}

// The same once the launch is over. It fades out as the car gets going: at speed an upshift must not spin them.
inline float low_speed_spin(float idle_rpm, float max_rpm, float throttle, float rpm, float road_rpm) {
    constexpr float kGas = 0.12f;  // throttle; with less nobody asks for it
    constexpr float kGone = 2.5f;  // of idle, at the road; full up to idle
    if (!std::isfinite(idle_rpm + max_rpm + throttle + rpm + road_rpm) || !(idle_rpm > 0.0f) || !(max_rpm > idle_rpm) || !(throttle > kGas))
        return 0.0f;
    return power_spin(idle_rpm, max_rpm, throttle, rpm) *
        std::clamp((kGone - road_rpm / idle_rpm) / (kGone - 1.0f), 0.0f, 1.0f);
}

} // namespace trans
