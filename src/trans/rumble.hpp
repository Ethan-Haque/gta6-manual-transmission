#pragma once

#include <algorithm>
#include <cmath>

// What the controller's motors tell about the clutch and missed shifts. The engine itself is the game's to tell: it has a rumble of its own.
// Pure logic, unit tested.
namespace trans {

struct RumbleInput {
    float engagement{}; // clutch: 0 open .. 1 closed
    float bite{};       // how far the pedal comes up before the clutch grips
    float rpm{};        // of the engine, 0 when it is off
    float wheel_rpm{};  // engine speed the wheels ask for
    float idle_rpm{};
    float max_rpm{};
    bool in_gear{};
    bool slipping{};      // the game slips the clutch: closed, the two speeds can differ a little and nothing slips
    bool game_rumbling{}; // the game moves the motors itself
    float rest_rpm{};     // where the engine settles, below idle while the car creeps in first; 0: at idle
};

struct Rumble {
    float low{};  // the heavy motor
    float high{}; // the light one
};

// The clutch is closing on an engine that runs, in gear: only then the two below can be felt.
inline bool clutch_grips(const RumbleInput& in) {
    return std::isfinite(in.engagement + in.bite + in.rpm + in.wheel_rpm) && in.in_gear && in.rpm > 0.0f && in.idle_rpm > 0.0f &&
        in.max_rpm > in.idle_rpm && in.engagement > in.bite;
}
// How much the clutch slips, 0..1. Hardly anything when pulling away gently.
inline float clutch_slip(const RumbleInput& in) {
    constexpr float kFrom = 0.05f, kFull = 0.25f; // of the maximum engine speed
    if (!in.slipping || !clutch_grips(in)) return 0.0f;
    return std::clamp((std::fabs(in.rpm - std::fabs(in.wheel_rpm)) / in.max_rpm - kFrom) / (kFull - kFrom), 0.0f, 1.0f);
}
// How far the engine is below the revs it settles at, 0..1: 1 is close to dying.
inline float lugging(const RumbleInput& in) {
    if (!clutch_grips(in)) return 0.0f;
    const float from = 0.97f * (in.rest_rpm > 0.0f ? std::min(in.rest_rpm, in.idle_rpm) : in.idle_rpm);
    return std::clamp((from - in.rpm) / std::max(from - 0.57f * in.idle_rpm, 0.1f * in.idle_rpm), 0.0f, 1.0f);
}

class RumbleMixer {
public:
    void stall() { hit({0.8f, 0.2f}, 0.3f); }
    void grind(bool missed) { hit({0.15f, missed ? 0.8f : 0.5f}, missed ? 0.3f : 0.15f); } // or only refused
    void rushed() { hit({0.05f, 0.25f}, 0.12f); } // the gear has not gone in: told, not punished
    void money_shift() { hit({1.0f, 0.8f}, 0.45f); }
    // A gear goes in: how heavy the lever is, and how crisp. Meant to stay below everything that tells of a mistake.
    void gear_in(float thunk, float click) {
        if (thunk > 0.0f || click > 0.0f) hit({std::min(thunk, 0.2f), std::min(click, 0.2f)}, 0.05f);
    }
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
        // What goes on for a while gives way to the game's own rumble. Only the short hits below come on top of it.
        if (!in.game_rumbling) {
            out.high = kBite * clutch_slip(in); // a fine buzz that tells where it bites, and goes when it holds
            out.low = 0.6f * lugging(in);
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
    static constexpr float kBite = 0.12f;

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
