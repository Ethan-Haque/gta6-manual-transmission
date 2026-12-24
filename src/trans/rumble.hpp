#pragma once

#include <algorithm>
#include <cmath>

// What the controller's motors tell about the clutch and the engine. Pure logic, unit tested.
namespace trans {

struct RumbleInput {
    float engagement{}; // clutch: 0 open .. 1 closed
    float bite{};       // how far the pedal comes up before the clutch grips
    float rpm{};        // of the engine, 0 when it is off
    float wheel_rpm{};  // engine speed the wheels ask for
    float idle_rpm{};
    float max_rpm{};
    bool in_gear{};
};

struct Rumble {
    float low{};  // the heavy motor
    float high{}; // the light one
};

class RumbleMixer {
public:
    void stall() { hit({0.8f, 0.2f}, 0.3f); }
    void grind(bool missed) { hit({0.15f, missed ? 0.8f : 0.5f}, missed ? 0.3f : 0.15f); } // or only refused
    void money_shift() { hit({1.0f, 0.8f}, 0.45f); }
    // A downshift with revs this far off, of the maximum engine speed; `clean` is still a match and stays silent.
    void missed_match(float miss, float clean) {
        const float over = std::fabs(miss) - clean;
        if (!(over > 0.0f)) return; // also NaN
        const float strength = std::min(0.25f + 2.0f * over, 0.7f);
        hit({strength, 0.3f * strength}, 0.18f);
    }

    // The motors for this frame, 0..1. `strength` is the player's setting.
    Rumble update(const RumbleInput& in, float strength, float dt) {
        Rumble out;
        const float sum = in.engagement + in.bite + in.rpm + in.wheel_rpm;
        if (std::isfinite(sum) && in.in_gear && in.rpm > 0.0f && in.idle_rpm > 0.0f && in.max_rpm > in.idle_rpm && in.engagement > in.bite) {
            // The clutch slips: a fine buzz that tells where it bites, and goes when it holds.
            const float slip = std::fabs(in.rpm - std::fabs(in.wheel_rpm)) / in.max_rpm;
            out.high = 0.25f * std::clamp((slip - kHolds) / 0.12f, 0.0f, 1.0f);
            // Below idle the engine shakes, harder the closer it is to dying.
            out.low = 0.6f * std::clamp((0.97f * in.idle_rpm - in.rpm) / (0.4f * in.idle_rpm), 0.0f, 1.0f);
        }
        if (left_ > 0.0f) {
            const float now = left_ / length_; // fades out
            out.low = std::max(out.low, pulse_.low * now);
            out.high = std::max(out.high, pulse_.high * now);
            left_ -= std::max(dt, 0.0f);
        }
        const float scale = std::isfinite(strength) ? std::clamp(strength, 0.0f, 1.0f) : 0.0f;
        return {out.low * scale, out.high * scale};
    }

    void reset() { *this = RumbleMixer{}; }

private:
    static constexpr float kHolds = 0.03f; // of the maximum engine speed: a clutch that no longer slips

    // The stronger one wins: a stall right after a money shift does not cut it short.
    void hit(Rumble pulse, float seconds) {
        const float now = left_ > 0.0f ? std::max(pulse_.low, pulse_.high) * left_ / length_ : 0.0f;
        if (std::max(pulse.low, pulse.high) < now) return;
        pulse_ = pulse;
        left_ = length_ = seconds;
    }

    Rumble pulse_{};
    float left_{}, length_{1.0f};
};

} // namespace trans
