#pragma once

#include <algorithm>
#include <cmath>

// How much load the engine sound hears off the throttle. Pure logic, unit tested.
namespace trans {

class CoastSound {
public:
    // The throttle for the sound. `revs`: 0 at idle .. 1 at the top. `amount`: 0 leaves the game's sound alone.
    float update(float throttle, float revs, float amount, float dt) {
        const float target = std::clamp(amount, 0.0f, 1.0f) * std::clamp((revs - kFrom) / (kFull - kFrom), 0.0f, 1.0f);
        if (!std::isfinite(throttle) || !(target > 0.0f) || std::fabs(throttle) >= target) {
            level_ = 0.0f;
            return throttle;
        }
        // Starts at the real value, so that the game notices that the player lifted off.
        const float heard = std::max(std::fabs(throttle), std::min(level_, target));
        level_ = std::min(target, heard + (dt > 0.0f ? dt : 0.0f) / kFadeIn);
        return throttle < 0.0f ? -heard : heard;
    }

    void reset() { level_ = 0.0f; }

private:
    static constexpr float kFrom = 0.05f, kFull = 0.4f; // idle stays quiet
    static constexpr float kFadeIn = 0.3f;              // seconds, for full load
    float level_{};
};

} // namespace trans
