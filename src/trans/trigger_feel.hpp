#pragma once

#include "trans/rumble.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

// What the gas trigger of a DualSense tells while driving with the manual box. The trigger is free unless there is something to tell.
// Pure logic, unit tested.
namespace trans {

// A vibration of the trigger, over its whole way. Amplitude 0..8, 0 leaves it free; frequency in Hz.
struct TriggerEffect {
    std::uint8_t amplitude{};
    std::uint8_t frequency{};
    friend bool operator==(const TriggerEffect&, const TriggerEffect&) = default;
};

// How much the driven tyres have let go, 0..1. `spin`: how much faster than the road the fastest driven wheel turns, m/s.
// `slide`: SlideAmount. Pulling away hard on a good road the wheels turn 5 to 15 % faster than it, which is grip; recorded drifts had 45 to 105 %.
inline float grip_lost(float spin, float speed, float slide) {
    constexpr float kLeastSpin = 1.5f, kSlowest = 3.0f; // m/s
    constexpr float kFrom = 0.2f, kFull = 1.0f;         // of the road's speed
    constexpr float kSliding = 0.6f;                    // the wheels may hardly spin in a long drift
    if (!std::isfinite(spin + speed + slide)) return 0.0f;
    const float share = spin > kLeastSpin ? std::clamp((spin / std::max(speed, kSlowest) - kFrom) / (kFull - kFrom), 0.0f, 1.0f) : 0.0f;
    return std::max(share, kSliding * std::clamp(slide, 0.0f, 1.0f));
}

// Only what happens with the foot on the gas: the player lets go of the trigger to shift, so gears are for the grips to tell.
class TriggerFeel {
public:
    // For this frame. `throttle` is the player's pedal, `strength` their setting, `lost` is grip_lost() and `tyres` their setting
    // for it, which is one of its own: a drift goes on for long. An engine about to die comes first, then the tyres.
    TriggerEffect update(const RumbleInput& in, float throttle, float strength, float lost = 0.0f, float tyres = 0.0f) {
        const bool running = std::isfinite(in.rpm + in.max_rpm + throttle) && in.rpm > 0.0f && in.max_rpm > 0.0f;
        const float revs = running ? in.rpm / in.max_rpm : 0.0f;
        limiter_ = running && throttle > 0.1f && revs > (limiter_ ? kLimiterOff : kLimiterOn);

        const auto share = [](float setting) { return std::isfinite(setting) ? std::clamp(setting, 0.0f, 1.0f) : 0.0f; };
        float scale = share(strength);
        if (!(scale > 0.0f)) return {}; // the trigger is the game's

        float amplitude = 0.0f;
        std::uint8_t frequency = 0;
        if (lugging(in) > 0.0f) {
            amplitude = kTremble;
            frequency = kTrembleHz;
        } else if (running && throttle > 0.1f && in.engagement > in.bite && lost > 0.0f && share(tyres) > 0.0f) { // the gas is what makes them slide
            amplitude = 2.0f + 5.0f * std::min(lost, 1.0f);
            scale = share(tyres);
            frequency = 22;
        } else if (limiter_) { // a hint: more than the least there is was far too much
            amplitude = 1.0f;
            frequency = 45;
        } else if (clutch_slip(in) > 0.0f) {
            amplitude = kTremble;
            frequency = kTrembleHz;
        }
        if (!(amplitude > 0.0f)) return {};
        return {static_cast<std::uint8_t>(std::clamp(std::lround(amplitude * scale), 1l, 8l)), frequency};
    }

    void reset() { *this = TriggerFeel{}; }

private:
    // Pulling away needs a steady gas, and a vibration moves the trigger that measures it (recorded: at amplitude 2 to 7 and 12 Hz a gas
    // held at 0.36 read 0.13 to 0.31, and the engine died of it). At 1 it stays where the finger has it; the grips tell how close a stall is.
    static constexpr float kTremble = 1.0f;
    static constexpr std::uint8_t kTrembleHz = 30;
    static constexpr float kLimiterOn = 0.98f, kLimiterOff = 0.96f; // of the maximum engine speed
    bool limiter_{};
};

} // namespace trans
