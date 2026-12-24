#pragma once

#include "trans/free_rev.hpp"

#include <algorithm>
#include <cmath>

// Letting the clutch out after a downshift. Pure logic, unit tested.
//
// The game's engine has hardly any flywheel, so a missed match is gone before it is noticed. Here the engine has
// a speed of its own until it turns with the wheels: the clutch drags it there slowly while the car pays for it,
// and gas can send it past them.
namespace trans {

struct DownshiftConfig {
    float bite{0.15f}; // how far the pedal comes up before the clutch grips at all
    float time{0.4f};  // seconds to drag the revs 2000 rpm without gas
    float kick{2.5f};  // how hard a mismatch hits the car: 2 is the engine's peak torque
    FreeRevConfig revs{};
};

struct DownshiftInput {
    float engagement{}; // pedal: 0 pressed .. 1 released
    float throttle{};   // the player's, 0..1
    float engine_rpm{}; // the game's engine, taken over when the clutch starts to bite
    float wheel_rpm{};  // engine speed the wheels ask for in this gear
    float idle_rpm{};
    float max_rpm{};
    float dt{};
};

struct DownshiftOutput {
    bool active{};      // false: the game's engine and the normal clutch are in charge
    bool met{};         // it has just ended with engine and wheels turning together
    bool judged{};      // in this step the clutch came halfway in: `miss` tells how well the revs matched
    float miss{};       // rpm above (positive) or below the wheels
    float engagement{}; // to give the game
    float rpm{};        // simulated engine speed
};

class DownshiftEngine {
public:
    DownshiftOutput update(const DownshiftInput& in, const DownshiftConfig& config) {
        const float sum = in.engagement + in.throttle + in.engine_rpm + in.wheel_rpm + in.idle_rpm + in.max_rpm + in.dt +
            config.time + config.kick;
        const float bite = std::clamp(config.bite, 0.0f, 0.9f);
        const float travel = std::clamp((in.engagement - bite) / (1.0f - bite), 0.0f, 1.0f);
        if (!std::isfinite(sum) || !(in.idle_rpm > 0.0f) || !(in.max_rpm > in.idle_rpm) || !(travel > 0.0f)) {
            release();
            return {};
        }
        if (!active_) {
            active_ = true;
            speed_ = std::clamp(in.engine_rpm, in.idle_rpm, in.max_rpm);
        }
        DownshiftOutput out;
        const float dt = std::clamp(in.dt, 0.0f, 0.05f);
        const float wheels = std::fabs(in.wheel_rpm);
        const float target = std::clamp(wheels, in.idle_rpm, in.max_rpm); // all the engine can do in too low a gear
        const float grip = travel * std::sqrt(travel);

        if (!judged_ && travel >= 0.5f) {
            judged_ = true;
            out.judged = wheels > kSlow * in.idle_rpm; // slower is pulling away: nothing to match
            out.miss = speed_ - wheels;
        }

        // With the pedal up the clutch grips harder and harder, so that it catches whatever the engine does.
        if (in.engagement >= 0.99f) released_ += dt;
        const float growth = released_ / kCatchTime;
        const float pull = kStandardMiss / std::clamp(config.time, 0.05f, 2.0f) * grip * (1.0f + growth * growth);
        // The engine's friction is left out: how long a miss lasts is up to `time`.
        cut_ -= dt;
        const float gas = cut_ > 0.0f ? 0.0f : std::clamp(in.throttle, 0.0f, 1.0f);
        const float push = std::max(0.0f, free_rev_rate(speed_, gas, in.idle_rpm, in.max_rpm, config.revs)) *
            (1.0f - kLoad * travel);

        const float free = speed_ + push * dt;
        const float gap = free - target;
        const bool together = std::fabs(gap) <= pull * dt;
        if (in.engagement >= kLockPedal && pull >= push && (together || std::fabs(gap) < kLockedSlip * in.max_rpm)) {
            const bool judged = out.judged;
            const float miss = out.miss;
            release();
            return {false, true, judged, miss, 0.0f, target};
        }
        speed_ = together ? target : free - std::copysign(pull * dt, gap);
        if (speed_ >= in.max_rpm && push > 0.0f) cut_ = kLimiterCut;
        speed_ = std::clamp(speed_, in.idle_rpm, in.max_rpm);

        // The game turns the engagement into a torque that pulls engine and wheels together. This is set apart from
        // the revs above: the torque that moves a real engine this slowly would hardly be felt.
        const float off = std::min(1.0f, std::fabs(speed_ - wheels) / (kFullKick * in.max_rpm));
        const float share = off * off * (3.0f - 2.0f * off); // a near match is forgiven, a real miss is not
        // At walking pace too many revs are a launch, not a mistake.
        const float moving = std::clamp((wheels / in.idle_rpm - kSlow) / kSlow, 0.0f, 1.0f);
        const float push_kick = kLaunchPush + (kPush - kLaunchPush) * moving;
        const float torque = 0.5f * std::clamp(config.kick, 0.0f, 10.0f) * share * (speed_ > wheels ? push_kick : 1.0f);
        out.active = true;
        out.engagement = std::min(grip * torque / kGameClutch, kMaxEngagement);
        out.rpm = speed_;
        return out;
    }

    void release() { *this = DownshiftEngine{}; }

private:
    static constexpr float kStandardMiss = 2000.0f; // rpm
    static constexpr float kCatchTime = 0.3f;       // seconds with the pedal up until the clutch pulls twice as hard
    static constexpr float kLoad = 0.2f;            // of the engine's free climb, lost with the clutch fully in
    static constexpr float kLockPedal = 0.6f;
    static constexpr float kLockedSlip = 0.03f;     // of the maximum engine speed
    static constexpr float kFullKick = 0.16f;       // the same: smaller misses hit softer
    static constexpr float kPush = 0.95f;           // how hard too many revs shove the car, of what too few hold it back
    static constexpr float kLaunchPush = 0.6f;      // the same at walking pace
    static constexpr float kSlow = 1.5f;            // of idle, at the wheels
    static constexpr float kGameClutch = 0.85f;     // the game's clutch at full engagement, of the peak torque
    static constexpr float kMaxEngagement = 2.5f;

    bool active_{}, judged_{};
    float speed_{};
    float cut_{};
    float released_{}; // seconds with the pedal up
};

// Misses up to these, of the maximum engine speed: the first takes practice, the second any decent blip.
constexpr float kPerfectMatch = 0.03f;
constexpr float kCleanMatch = 0.08f;

} // namespace trans
