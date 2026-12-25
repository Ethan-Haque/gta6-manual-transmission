#pragma once

#include <algorithm>
#include <cmath>

// The engine with nothing attached to it: neutral, or the clutch pressed. Pure logic, unit tested.
namespace trans {

struct FreeRevConfig {
    float rise_time{0.5f}; // seconds from idle to the limiter at full throttle
    float fall_time{0.9f}; // seconds back to idle off the throttle
};

// How fast an engine with no load changes speed, per second. `pedal` is 0..1.
inline float free_rev_rate(float speed, float pedal, float idle, float max, const FreeRevConfig& config) {
    const float range = max - idle;
    const float revs = std::clamp((speed - idle) / range, 0.0f, 1.0f);
    const float rise = range / std::max(config.rise_time, 0.05f);
    const float drag = range / std::max(config.fall_time, 0.05f) * (0.6f + 0.8f * revs); // higher revs, more friction
    return pedal * rise - (1.0f - pedal) * drag;
}

constexpr float kLimiterCut = 0.05f; // seconds without fuel at the limiter

// The game holds an unloaded engine to about a quarter throttle, and raises its revs by itself when a
// lower gear is selected. Here only the pedal moves them.
class FreeRev {
public:
    // The next engine speed, in any unit. `current` is only taken over when the clutch has just opened.
    float update(float current, float throttle, float idle, float max, float dt, const FreeRevConfig& config) {
        if (!std::isfinite(current) || !(idle > 0.0f) || !(max > idle)) {
            release();
            return current;
        }
        if (!running_) {
            speed_ = current;
            cut_ = 0.0f;
            running_ = true;
        }
        if (!(dt > 0.0f)) return speed_;
        dt = std::min(dt, 0.05f);
        cut_ -= dt;
        const float pedal = cut_ > 0.0f || !(throttle > 0.0f) ? 0.0f : std::min(throttle, 1.0f);
        speed_ += free_rev_rate(speed_, pedal, idle, max, config) * dt;
        if (speed_ >= max) {
            speed_ = max;
            cut_ = kLimiterCut;
        }
        speed_ = std::max(speed_, idle);
        return speed_;
    }

    void release() { running_ = false; }

private:
    float speed_{};
    float cut_{};
    bool running_{};
};

} // namespace trans
