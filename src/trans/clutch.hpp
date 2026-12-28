#pragma once

#include "trans/tyres.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

// How the player's clutch is combined with the game's own. Pure logic, unit tested.
namespace trans {

struct ClutchState {
    float raw{};    // the game's engagement before smoothing: 0 open .. 1 closed
    float smooth{}; // what its clutch torque uses
    float target{};
};

// The player can only open the clutch further than the game does: with the pedal up the game
// stays in charge (it slips the clutch when pulling away and during its shifts).
inline ClutchState limit_clutch(ClutchState game, float engagement) {
    if (!(engagement < 0.999f)) return game; // also NaN: leave the game alone
    engagement = std::max(0.0f, engagement);
    game.raw = std::min(game.raw, engagement);
    game.smooth = std::min(game.smooth, engagement);
    // The game cuts the throttle while target and engagement differ (it reads that as a shift).
    game.target = game.smooth;
    return game;
}

// The pedal is the clutch: the game no longer slips it when braking or pulling away.
inline ClutchState direct_clutch(ClutchState game, float engagement) {
    if (!(engagement >= 0.0f)) return game; // also NaN
    engagement = std::min(engagement, 1.0f);
    return {engagement, engagement, engagement};
}

struct SlipConfig {
    float bite{0.15f};     // how far the pedal comes up before the clutch grips at all
    float sync_time{0.15f}; // seconds to pull a 2000 rpm mismatch together
};

struct SlipInput {
    float engagement{};  // pedal: 0 pressed .. 1 released
    float engine_rpm{};
    float wheel_rpm{};   // engine speed the wheels ask for in this gear
    float max_rpm{};
    float dt{};
    bool stuck{}; // the game says the two sides no longer slip; the speeds alone cannot tell under braking
    bool slipping{}; // the game says they still do, however close the speeds are
    float road_rpm{-1.0f}; // engine speed the road asks for, whatever the wheels do; negative: not known
    float slide{};         // SlideAmount: in a drift the wheels are meant to spin
    float spin_rpm{};      // the wheels may always turn this much faster than the road, see low_speed_spin()
    float travel_rpm{-1.0f}; // as road_rpm, for all of the car's speed, sideways too; negative: not known
};

// A clutch that slips. The game's one overpowers the engine at around half engagement, so the revs
// snap to the wheels as if they had been matched. How hard it bites for a given engagement varies,
// so the grip is steered by how fast the two speeds really approach each other.
class SlipClutch {
public:
    // The engagement to give the game. Above 1 while slipping: the game's clutch at full engagement slips at
    // about 0.8 times the engine's peak torque, so at full throttle it would never catch.
    float update(const SlipInput& in, const SlipConfig& config) {
        if (!(in.engagement >= 0.0f)) return 1.0f; // also NaN
        const float pedal = std::min(in.engagement, 1.0f);
        const float gap = in.engine_rpm - in.wheel_rpm;
        const float slip = std::fabs(gap);
        if (!std::isfinite(slip) || !(in.max_rpm > 0.0f)) return pedal;

        const float bite = std::clamp(config.bite, 0.0f, 0.9f);
        const float travel = std::max(0.0f, (pedal - bite) / (1.0f - bite));
        const float allowed = travel * std::sqrt(travel); // progressive, full with the pedal up
        if (allowed <= 0.0f) {
            release();
            return 0.0f;
        }
        if (locked_ && pedal < kUnlockPedal) release();
        const bool met = slip < kLockedSlip * in.max_rpm || gap * last_gap_ < 0.0f // or passed within one step
            || (in.stuck && last_slip_ >= 0.0f);
        last_gap_ = gap;
        if (!locked_ && met) locked_ = pedal >= kUnlockPedal;
        if (locked_ && !in.slipping) held_ = true;
        // The speeds have met, but the game still slips the clutch. At its normal strength the engine could not
        // hold spinning wheels in a high gear, and the game would cut the throttle to match them.
        // Nor may it count as held at low speed while the engine is away: the game cuts the throttle to match the revs then
        // (recorded: 5500 to 1300 rpm at full gas).
        const bool away_again = gap > kLockedSlip * in.max_rpm;
        if (locked_ && !held_ && (away_again || in.wheel_rpm > kRolling * in.max_rpm)) {
            weak_ = false;
            // The engine has got away again: the tyres have to give way here as well, or it never comes back (recorded: 9 s of slipping).
            if (away_again) let_spin(pedal, in.dt);
            // Only a little more than the engine makes: all of kMaxGrip here gave the car 6 m/s for nothing (recorded).
            // Unless the engine gets away again: at full gas it can be stronger than that (recorded: 1.4 s of slipping).
            const float away = std::clamp((gap / in.max_rpm - kAwayFrom) / (kAwayFull - kAwayFrom), 0.0f, 1.0f);
            return std::min(full_grip(travel), kHoldGrip + (kMaxGrip - kHoldGrip) * away) * tyres(in);
        }
        if (locked_) {
            weak_ = !held_;
            return allowed;
        }

        if (last_slip_ < 0.0f) { // starts to bite
            start_slip_ = last_slip_ = slip;
            closing_ = 0.0f;
        } else if (in.dt > 0.0f) {
            const float dt = std::min(in.dt, 0.05f);
            closing_ += ((last_slip_ - slip) / dt - closing_) * std::min(1.0f, dt / kSmoothing);
            last_slip_ = slip;
            // Large mismatches (a launch at full revs) go faster, or they would take a second.
            const float sync = std::max(config.sync_time, 0.05f);
            const float wanted = std::max(2000.0f, start_slip_ / 1.5f) / sync;
            const float parting = closing_ < 0.0f ? 3.0f : 1.0f; // the engine is winning: that has to stop first
            grip_ += std::clamp((wanted - closing_) / wanted, -2.0f, 3.0f) * parting * kGripRate * dt;
            // With the pedal up it always catches, whatever the engine does.
            let_spin(pedal, dt);
            grip_ = std::clamp(grip_, std::min(1.0f, kStartGrip + released_ / kCatchTime), kMaxGrip);
        }
        // Pulling away keeps the game's strength, or letting go would stall the engine or spin the wheels.
        // At speed the soft start of the pedal would only give the engine time to flare.
        const bool rolling = in.wheel_rpm > kRolling * in.max_rpm;
        return rolling ? std::min(full_grip(travel), grip_) * tyres(in) : std::min({allowed, 1.0f, grip_});
    }

    // For shifts that are matched for the player: nothing is left to slip.
    void lock() { locked_ = held_ = true; }
    // Engine and wheels turn together now, but the game may still slip the clutch.
    void meet() {
        locked_ = handed_ = true;
        held_ = weak_ = false;
        tyres_.trust();
    }
    void release() { *this = SlipClutch{}; }
    // The clutch holds: nothing more to do.
    [[nodiscard]] bool locked() const noexcept { return locked_ && (held_ || weak_); }
    // The speeds have met, whether it holds yet or not.
    [[nodiscard]] bool joined() const noexcept { return locked_; }

private:
    static constexpr float kLockedSlip = 0.03f; // of the maximum engine speed
    static constexpr float kUnlockPedal = 0.6f; // pressed further than this it can slip again
    static constexpr float kStartGrip = 0.3f; // enough to hold back an engine at full throttle
    static constexpr float kGripRate = 8.0f;    // per second
    static constexpr float kCatchTime = 0.3f;   // seconds until full grip with the pedal up
    static constexpr float kMaxGrip = 2.5f;     // twice the engine's peak torque
    static constexpr float kRolling = 0.2f;     // of the maximum engine speed
    static constexpr float kSmoothing = 0.02f;  // seconds

    static constexpr float kHoldGrip = 1.3f;    // about 1.1 times the engine's peak torque
    static constexpr float kAwayFrom = 0.01f, kAwayFull = 0.05f; // of the maximum engine speed, above the wheels
    static constexpr float kMaySpin = 0.15f;    // of the road's speed: about all that tyres can do
    static constexpr float kSpinUp = 3.0f;      // of the road's speed more per second, while it does not catch
    static constexpr float kSpinFrom = 0.1f;    // seconds with the pedal up
    static constexpr float kDriftSpin = 1.5f;   // the same on top, in a slide

    // The wheels turn faster than the road after an upshift: a clutch stronger than the tyres only spins them.
    float tyres(const SlipInput& in) {
        if (!(in.road_rpm > 0.0f)) return 1.0f;
        const float excess = in.wheel_rpm - in.road_rpm;
        // The further round the car has come, the slower it moves along itself: a drift is measured by all of its speed
        // (recorded: at 67 degrees the clutch opened, and the wheels fell from 4370 to 1355 rpm in 0.07 s).
        const float slide = std::clamp(in.slide, 0.0f, 1.0f);
        const float base = in.road_rpm + slide * std::max(0.0f, in.travel_rpm - in.road_rpm);
        // Wheels that spun already when another model handed over may go on, until they slow down by themselves.
        if (std::exchange(handed_, false)) kept_ = std::max(0.0f, excess);
        kept_ = std::min(kept_, std::max(0.0f, excess));
        const float allowed = std::max({(kMaySpin + kDriftSpin * slide + spin_) * base, in.spin_rpm, kept_});
        return tyres_.update(excess, allowed, in.dt);
    }

    // Nor does it wait for the car to get as fast as the engine: the tyres give way (recorded: 1.4 s of slipping).
    void let_spin(float pedal, float dt) {
        if (pedal >= 0.99f && dt > 0.0f) released_ += std::min(dt, 0.05f); // also NaN: no time
        spin_ = kSpinUp * std::max(0.0f, released_ - kSpinFrom);
    }

    static float full_grip(float travel) { return travel * (1.0f + (kMaxGrip - 1.0f) * travel); }

    bool locked_{};
    bool held_{}; // and the game has said so
    bool weak_{}; // too slow to hold it harder: left to the game
    float grip_{kStartGrip};
    float start_slip_{};
    float last_slip_{-1.0f};
    float closing_{}; // rpm per second
    float last_gap_{};
    float released_{}; // seconds with the pedal up
    float spin_{};     // what the wheels may do on top by now
    bool handed_{};    // meet() was just called
    float kept_{};     // how much faster than the road the wheels turned then, or since
    TyreGrip tyres_;
};

// A stalled engine in gear drags on a moving car through its compression, but the wheels still turn it over.
// At full engagement it would lock them. A higher gear passes less of it to the wheels and the car would coast on for long, so
// there it drags harder. `gearing`: how many times shorter first gear is than this one.
constexpr float kDeadEngineGrip = 0.15f, kDeadEngineMost = 0.4f;
inline float dead_engine_clutch(float engagement, float gearing = 1.0f) {
    const float grip = gearing > 1.0f ? std::min(kDeadEngineGrip * gearing, kDeadEngineMost) : kDeadEngineGrip; // also NaN
    return std::min(engagement, grip);
}

// Once the car has all but stopped, the compression holds it. The game's clutch cannot: against an engine at 0 rpm it keeps
// slipping, and its torque changes sign from step to step, which pushed cars along on locked wheels (recorded: 0.6 m/s on
// the flat). So the brake holds the car then, with the clutch open. Not sooner, or it cuts off the lurch of a stall.
class DeadHold {
public:
    // Of a car whose engine is dead, in gear. Whether to hold it.
    bool update(float engagement, float speed, float dt) {
        speed = std::fabs(speed);
        if (!(engagement >= kCoupled) || !(speed < kPushed)) { // also NaN
            release();
            return false;
        }
        slow_ += std::max(dt, 0.0f);
        on_ = on_ || speed < kStopped || slow_ >= kGlides;
        return on_;
    }
    void release() noexcept { *this = DeadHold{}; }

private:
    static constexpr float kCoupled = 0.5f;
    static constexpr float kStopped = 0.15f, kPushed = 1.0f; // m/s
    static constexpr float kGlides = 0.8f; // seconds: on a hill the drag alone may never stop it
    bool on_{};
    float slow_{};
};

// The starter is still turning it, or it is dead: it cannot hold spinning wheels, nor have its revs judged.
inline bool barely_turns(float engine_rpm, float idle_rpm) { return !(engine_rpm >= 0.5f * idle_rpm); } // also NaN

// The game's engines have hardly any flywheel, so pulling one up to speed barely slows the car. While the
// clutch drags the engine up, its speed gains only a part of what the game gives it: the car has to put
// `weight` times the work in. (Not downwards: that would make upshifts surge.)
inline float dragged_up(float before, float after, float wheels, float weight) {
    if (!(weight > 1.0f) || !(after > before) || !(before < wheels)) return after; // also NaN
    return before + (after - before) / weight;
}

// The same engines gain 1000 rpm in 0.04 s when the clutch slips under power. Above the wheels' speed the
// engine climbs no faster than `rise` (in this step), which is what it does in neutral.
inline float limit_flare(float before, float after, float wheels, float rise) {
    if (!(rise > 0.0f) || !(after > wheels)) return after; // also NaN
    return std::min(after, std::max(before, wheels) + rise);
}

// The game's engine step knows no engagement above 1. Of a stronger clutch the engine would feel only that much while the
// wheels get all of it: at full gas it then never comes down to them. This takes off the rest. In rad/s, Nm and kg m2.
constexpr float kFullClutch = 0.85f; // the game's clutch at full engagement, of the peak torque
inline float held_back(float speed, float wheels, float engagement, float peak_torque, float inertia, float dt) {
    const float lost = (engagement - 1.0f) * kFullClutch * peak_torque / inertia * dt;
    if (!(inertia > 0.0f) || !(lost > 0.0f) || !(speed > wheels)) return speed; // also NaN
    return std::max(wheels, speed - lost);
}

} // namespace trans
