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

// Only what happens with the foot on the gas: the player lets go of the trigger to shift, so gears are for the grips to tell.
class TriggerFeel {
public:
    // For this frame. `throttle` is the player's pedal, `strength` their setting. The strongest reason wins.
    TriggerEffect update(const RumbleInput& in, float throttle, float strength) {
        const bool running = std::isfinite(in.rpm + in.max_rpm + throttle) && in.rpm > 0.0f && in.max_rpm > 0.0f;
        const float revs = running ? in.rpm / in.max_rpm : 0.0f;
        limiter_ = running && throttle > 0.1f && revs > (limiter_ ? kLimiterOff : kLimiterOn);

        float amplitude = 0.0f;
        std::uint8_t frequency = 0;
        if (const float lug = lugging(in); lug > 0.0f) {
            amplitude = 2.0f + 5.0f * lug;
            frequency = 12;
        } else if (limiter_) { // a hint: more than the least there is was far too much
            amplitude = 1.0f;
            frequency = 45;
        } else if (const float bite = clutch_slip(in); bite > 0.0f) {
            amplitude = 1.0f + bite;
            frequency = 30;
        }
        const float scale = std::isfinite(strength) ? std::clamp(strength, 0.0f, 1.0f) : 0.0f;
        if (!(amplitude * scale > 0.0f)) return {};
        return {static_cast<std::uint8_t>(std::clamp(std::lround(amplitude * scale), 1l, 8l)), frequency};
    }

    void reset() { *this = TriggerFeel{}; }

private:
    static constexpr float kLimiterOn = 0.98f, kLimiterOff = 0.96f; // of the maximum engine speed
    bool limiter_{};
};

} // namespace trans
