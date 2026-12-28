#pragma once

#include "trans/free_rev.hpp"
#include "trans/tyres.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

// Letting the clutch out after a downshift. Pure logic, unit tested.
//
// The game's engine has hardly any flywheel, so a missed match is gone before it is noticed. Here the engine has
// a speed of its own until it turns with the wheels: the clutch drags it there slowly while the car pays for it,
// and gas can send it past them. In a gear far too low for the speed it cannot follow at all: the wheels lock and it
// dies (a money shift).
namespace trans {

struct DownshiftConfig {
    float bite{0.15f}; // how far the pedal comes up before the clutch grips at all
    float time{0.4f};  // seconds to drag the revs 2000 rpm without gas
    float kick{2.5f};  // how hard a mismatch hits the car: 2 is the engine's peak torque
    FreeRevConfig revs{};
    bool stalling{true}; // a money shift kills the engine; false: it only locks the wheels for a moment
};

struct DownshiftInput {
    float engagement{}; // pedal: 0 pressed .. 1 released
    float throttle{};   // the player's, 0..1
    float engine_rpm{}; // the game's engine, taken over when the clutch starts to bite
    float wheel_rpm{};  // engine speed the wheels ask for in this gear
    float idle_rpm{};
    float max_rpm{};
    float dt{};
    float road_rpm{-1.0f}; // engine speed the road asks for, whatever the wheels do; negative: not known
    float driven_rpm{};    // engine speed the driven wheels turn at
};

struct DownshiftOutput {
    bool active{};      // false: the game's engine and the normal clutch are in charge
    bool met{};         // it has just ended with engine and wheels turning together
    bool judged{};      // in this step the clutch came halfway in: `miss` tells how well the revs matched
    float miss{};       // rpm above (positive) or below the wheels
    float engagement{}; // to give the game
    float rpm{};        // simulated engine speed
    bool money_shift{}; // in this step the wheels began to lock
    bool died{};        // and the engine did not survive it
};

// Wheels asking for more than this, of the maximum engine speed, are a money shift.
constexpr float kOverRev = 1.1f;

// The car has been driven in this gear, so that shifting down from it is a downshift: its clutch has caught or is fully in,
// slipping or not. Never with wheels too fast for the engine: that is a money shift, and letting the clutch out again another.
inline bool gear_taken(bool joined, bool slipping_freely, float pedal, float wheel_rpm, float max_rpm) {
    return (joined || (slipping_freely && pedal >= 0.99f)) && std::fabs(wheel_rpm) <= kOverRev * max_rpm;
}

class DownshiftEngine {
public:
    DownshiftOutput update(const DownshiftInput& in, const DownshiftConfig& config) {
        const float sum = in.engagement + in.throttle + in.engine_rpm + in.wheel_rpm + in.idle_rpm + in.max_rpm + in.dt +
            in.road_rpm + in.driven_rpm + config.time + config.kick;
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

        // Nothing gives way but the tyres: the clutch pulls the wheels down to an engine that cannot turn that fast.
        // The car keeps its speed, so once begun this does not depend on what the wheels ask for.
        if (!locking_ && !survived_ && travel >= 0.5f && wheels > kOverRev * in.max_rpm) {
            locking_ = true;
            out.money_shift = true;
        }
        if (locking_) {
            locked_ += dt * grip;
            speed_ = std::max(in.idle_rpm, speed_ - (in.max_rpm - in.idle_rpm) / kLockTime * dt);
            out.active = true;
            out.rpm = speed_;
            if (locked_ < kLockTime) {
                out.engagement = grip * kMaxEngagement;
                return out;
            }
            if (config.stalling) {
                out.died = true; // until the pedal goes down or the engine is off
                return out;
            }
            locking_ = false;
            survived_ = true;
        }

        // With the pedal up the clutch grips harder and harder, so that it catches whatever the engine does.
        if (in.engagement >= 0.99f) released_ += dt;
        const float growth = released_ / kCatchTime;
        const float pull = kStandardMiss / std::clamp(config.time, 0.05f, 2.0f) * grip * (1.0f + growth * growth);
        // The engine's friction is left out: how long a miss lasts is up to `time`.
        cut_ -= dt;
        const float gas_now = std::clamp(in.throttle, 0.0f, 1.0f);
        const float gas = cut_ > 0.0f ? 0.0f : gas_now;
        const float push = std::max(0.0f, free_rev_rate(speed_, gas, in.idle_rpm, in.max_rpm, config.revs)) *
            (1.0f - kLoad * travel);

        const float free = speed_ + push * dt;
        const float gap = free - target;
        const bool together = std::fabs(gap) <= pull * dt;
        // Real gas wants to go on, not to be matched: the tyres give way (recorded: 0.6 s at the limiter, until the player gave up).
        // Once they spin with the engine it is a clutch kick like any other.
        const float power = std::clamp((gas_now - kPowerFrom) / (1.0f - kPowerFrom), 0.0f, 1.0f);
        const bool spun_up = power > 0.0f && in.engagement >= 0.99f && in.road_rpm > 0.0f && wheels > kSpun * in.road_rpm &&
            gap >= 0.0f && gap < kSpunSlip * in.max_rpm;
        if (spun_up || (in.engagement >= kLockPedal && pull >= push && (together || std::fabs(gap) < kLockedSlip * in.max_rpm))) {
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
        const float spin = speed_ > wheels ? kPowerSpin * power * std::max(0.0f, released_ - kPowerAfter) : 0.0f;
        out.engagement = std::min(grip * torque / kGameClutch, kMaxEngagement) * tyres(in, wheels, share * config.kick, spin, dt);
        out.rpm = speed_;
        return out;
    }

    void release() { *this = DownshiftEngine{}; }
    // A money shift is under way: slow wheels are locked ones then, not a car that pulls away.
    [[nodiscard]] bool locking() const noexcept { return locking_; }

private:
    // How much of the kick the tyres take: they slip further for a harder one.
    float tyres(const DownshiftInput& in, float wheels, float kick, float spin, float dt) {
        if (!(in.road_rpm > 0.0f)) return 1.0f;
        const float allowed = (std::max(kLeastSlip, kSlipPerKick * kick) + spin) * in.road_rpm;
        const bool brakes = speed_ < wheels;
        // Wheels slower than the engine would be pushed by it, though the car is faster than both.
        if (brakes && in.driven_rpm <= speed_) return 0.0f;
        return tyres_.update(brakes ? in.road_rpm - in.driven_rpm : in.driven_rpm - in.road_rpm, allowed, dt);
    }

    static constexpr float kSlipPerKick = 0.025f, kLeastSlip = 0.01f; // of the road's speed
    static constexpr float kPowerFrom = 0.4f;   // throttle
    static constexpr float kPowerSpin = 12.0f;  // of the road's speed more per second, at full gas
    static constexpr float kPowerAfter = 0.05f; // seconds with the pedal up
    static constexpr float kSpun = 1.3f;        // of the road's speed
    static constexpr float kSpunSlip = 0.12f;   // of the maximum engine speed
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
    static constexpr float kLockTime = 0.3f;        // seconds the wheels lock before the engine dies

    bool active_{}, judged_{};
    bool locking_{}, survived_{};
    float locked_{};   // seconds, fewer with the clutch half in
    float speed_{};
    float cut_{};
    float released_{}; // seconds with the pedal up
    TyreGrip tyres_;
};

// Misses up to these, of the maximum engine speed: the first takes practice, the second any decent blip.
constexpr float kPerfectMatch = 0.03f;
constexpr float kCleanMatch = 0.08f;
// The same for upshifts. The revs need time to fall, so even a good quick shift lets the clutch in with some to spare:
// recorded ones were 0.19 to 0.38 above.
constexpr float kPerfectUpshift = 0.10f;
constexpr float kCleanUpshift = 0.25f;

// How well the revs had fallen when the clutch came halfway in after an upshift. It only watches: the car is not
// pushed, as the game's light engines would make every upshift surge.
class UpshiftJudge {
public:
    void arm() { armed_ = true; }
    void disarm() { armed_ = false; }
    // Once per upshift: rpm above (positive) or below the wheels.
    std::optional<float> update(float engagement, float bite, float engine_rpm, float wheel_rpm, float idle_rpm) {
        const float from = std::clamp(bite, 0.0f, 0.9f);
        const float wheels = std::fabs(wheel_rpm);
        if (!armed_ || !((engagement - from) / (1.0f - from) >= 0.5f)) return std::nullopt;
        armed_ = false;
        if (!std::isfinite(engine_rpm) || !(wheels > 1.5f * idle_rpm)) return std::nullopt; // slower is pulling away
        return engine_rpm - wheels;
    }

private:
    bool armed_{};
};

} // namespace trans
