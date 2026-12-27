#pragma once

#include <algorithm>
#include <cmath>

// How values on the gauge move, the same at every frame rate. Pure logic, unit tested.
namespace motion {

// Covers most of the way in 1 / rate seconds.
inline float approach(float value, float target, float rate, float dt) {
    return value + (target - value) * (1.0f - std::exp(-dt * rate));
}

// At a constant speed: the whole way from 0 to 1 takes `seconds`.
inline float ramp(float value, bool up, float seconds, float dt) {
    return std::clamp(value + (up ? dt : -dt) / seconds, 0.0f, 1.0f);
}

inline float smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Damping 1 arrives without passing the target, less swings past it.
struct Spring {
    float at{}, speed{};

    void put(float where) { at = where; speed = 0.0f; }
    void update(float target, float stiffness, float damping, float dt) {
        const int steps = std::clamp(static_cast<int>(std::ceil(dt * 960.0f)), 1, 240); // a long frame must not throw it off
        const float h = std::min(dt, 0.25f) / static_cast<float>(steps);
        for (int i = 0; i < steps; ++i) {
            speed += ((target - at) * stiffness * stiffness - 2.0f * damping * stiffness * speed) * h;
            at += speed * h;
        }
    }
};

// The mark for the revs that match a gear. It comes and goes with the clutch and belongs to another gear after each shift.
struct Marker {
    static constexpr float kFadeIn = 0.12f, kHold = 0.1f, kFadeOut = 0.25f; // seconds
    static constexpr float kStiffness = 36.0f; // to another gear's revs in about 0.15 s

    Spring place;
    float shown{};  // 0 hidden .. 1 visible
    float filled{}; // 1: the revs match

    // `target` is negative while there is nothing to match.
    void update(float target, bool matched, float dt) {
        const bool wanted = target >= 0.0f;
        if (wanted) {
            target = std::clamp(target, 0.0f, 1.0f);
            if (shown <= 0.0f) { // nobody saw where it was: it appears where it belongs
                place.put(target);
                filled = 0.0f;
            } else {
                place.update(target, kStiffness, 1.0f, dt);
            }
            missing_ = 0.0f;
        } else {
            missing_ += dt;
        }
        if (wanted || missing_ > kHold) shown = ramp(shown, wanted, wanted ? kFadeIn : kFadeOut, dt);
        if (wanted) filled = approach(filled, matched ? 1.0f : 0.0f, 25.0f, dt);
    }

private:
    float missing_{};
};

} // namespace motion
