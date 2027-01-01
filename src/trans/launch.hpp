#pragma once

#include "trans/tyres.hpp"

#include <algorithm>
#include <cmath>

// Pulling away and stalling. Pure logic, unit tested.
//
// Below idle road speed the game holds its engine at idle whatever the clutch takes from it, so letting the
// clutch out drives the car off with full clutch torque, gas or not. Here the engine has a speed of its own
// until it turns with the wheels: the clutch slows it down, only its real torque pulls it up, and it can die.
namespace trans {

constexpr float kEasySecond = 1.0f, kHardSecond = 0.9f, kEasyThird = 0.6f, kHardThird = 0.8f; // see gear_mercy(); without assist it is less to begin with
constexpr float kCrawlerSpeed = 4.5f / 3.6f; // m/s: a first gear that idles slower is a crawler
constexpr float kSlowestCreep = 0.7f; // of idle: far enough above the revs at which an engine dies

// The share of idle at which a car in first rolls along off the gas. `rpm`: what the engine turns at the speed wanted for that.
inline float creep_share(float rpm, float idle_rpm) {
    if (!std::isfinite(rpm) || !(rpm > 0.0f) || !(idle_rpm > 0.0f)) return 1.0f;
    return std::clamp(rpm / idle_rpm, kSlowestCreep, 1.0f);
}

// How much an engine that bogs down with gas is spared by slipping the clutch for the player, 0..1. The taller the gear, the longer that
// would take: 1st and 2nd are for pulling away, 3rd burns the clutch, and above that the engine has to die. `crawler`: first gear is
// so short that the next one is the usual first.
inline float gear_mercy(int gear, bool assist, bool crawler = false) {
    if (crawler) --gear;
    if (gear <= 1) return 1.0f; // also reverse
    if (gear == 2) return assist ? kEasySecond : kHardSecond;
    if (gear == 3) return assist ? kEasyThird : kHardThird;
    return 0.0f;
}

struct LaunchConfig {
    float bite{0.15f};            // how far the pedal comes up before the clutch grips at all
    float inertia{0.25f};         // of engine and flywheel, kg m2
    bool stalling{true};
    bool assist{true};            // with gas, slip the clutch no harder than the engine can take
    float assist_throttle{0.06f}; // up to this throttle there is no help, from twice this all of it
    float lurch{3.0f};            // how much harder than in reality a stalling engine throws the car
};

struct LaunchInput {
    float engagement{};    // pedal: 0 pressed .. 1 released
    float throttle{};      // the player's, 0..1
    float engine_rpm{};    // the game's engine
    float wheel_rpm{};     // engine speed the wheels ask for in this gear
    float idle_rpm{};
    float max_rpm{};
    float engine_torque{}; // of the game's engine, Nm: negative off the throttle
    float peak_torque{};   // Nm
    float dt{};
    bool against{};        // the car rolls against the selected gear
    float road_rpm{-1.0f}; // engine speed the road asks for, whatever the wheels do; negative: not known
    float driven_rpm{};    // engine speed the driven wheels turn at, negative against the selected gear
    float mercy{1.0f};     // see gear_mercy()
    float creep{1.0f};     // share of idle at which the engine settles once the car rolls along off the gas
};

struct LaunchOutput {
    bool active{};      // false: the game's engine and the normal clutch are in charge
    bool met{};         // it has just ended with engine and wheels turning together
    bool died{};
    float engagement{}; // to give the game
    float rpm{};        // simulated engine speed
    float rest_rpm{};   // where it settles now: idle, or less while the car creeps
};

class LaunchEngine {
public:
    LaunchOutput update(const LaunchInput& in, const LaunchConfig& config) {
        const float sum = in.engagement + in.throttle + in.engine_rpm + in.wheel_rpm + in.idle_rpm + in.max_rpm +
            in.engine_torque + in.peak_torque + in.dt + in.road_rpm + in.driven_rpm + in.creep + in.mercy;
        const float bite = std::clamp(config.bite, 0.0f, 0.9f);
        const float travel = std::clamp((in.engagement - bite) / (1.0f - bite), 0.0f, 1.0f);
        if (!std::isfinite(sum) || !(in.idle_rpm > 0.0f) || !(in.max_rpm > in.idle_rpm) || !(in.peak_torque > 1.0f) ||
            !(travel > 0.0f)) {
            release();
            return {};
        }
        const float idle = in.idle_rpm;
        // Rolling against the gear, wheels that still turn with the road load the engine as standing ones do. Once they
        // spin the engine's way it can catch them, though the car itself has not turned round yet.
        const float wheels = in.against ? std::max(0.0f, in.driven_rpm) : std::fabs(in.wheel_rpm);
        // Off the gas an engine that turns with the wheels is taken over just above idle: at idle the game's
        // clutch pushes with all it has for a step (recorded: 10600 Nm), and the car would never get below.
        // With help it was handed to and fro there, and jerked every 0.6 to 0.9 s.
        const bool coasting = !in.against && in.throttle <= config.assist_throttle;
        const bool lugging = coasting && in.engagement >= kPedalUp && wheels < kTakeOver * idle &&
            std::fabs(in.engine_rpm - wheels) < kTurnsWith * idle;
        if (!active_) {
            if (wheels >= idle && !in.against && !lugging) return {};
            active_ = true;
            speed_ = std::clamp(in.engine_rpm, 0.0f, in.max_rpm);
            // Revved up before letting go: that counts as gas, for a while.
            revved_ = speed_ > kRevved * idle ? kRevvedTime : 0.0f;
            rolling_ = moved_ = wheels > kRolling * idle;
            if (lugging && wheels >= idle) {
                together_ = driven_ = true;
                grip_ = kGrip * in.peak_torque; // the clutch is not only beginning to bite
            }
        }
        if (dead_) return {true, false, true, 0.0f, speed_, idle};

        const float dt = std::clamp(in.dt, 0.0f, 0.05f);
        const float to_rpm = kRpmPerRadian / std::clamp(config.inertia, 0.05f, 8.0f); // rpm per second and Nm
        // The game's throttle does not always follow the pedal while the clutch bites: a truck's engine gave 7 % of its
        // torque at full gas. The pedal is worth at least this much, short of the limiter.
        const float pedal = std::clamp(in.throttle, 0.0f, 1.0f);
        const float made = pedal > 0.0f && speed_ < 0.98f * in.max_rpm
            ? std::max(in.engine_torque, (pedal * (kPedalTorque + kDrag) - kDrag) * in.peak_torque) : in.engine_torque;
        const float combustion = made > 0.0f ? made * std::min(1.0f, speed_ / idle) : made;
        // A car that got going has only a weak idle control to live on: up a hill or in a high gear it is dragged down, and
        // too low it dies. Pulling away has more, or nobody could let the clutch out without gas.
        const float creep = std::clamp(in.creep, kSlowestCreep, 1.0f);
        if (!coasting || config.assist) driven_ = false;
        else if (together_ && wheels >= kGotGoing * creep * idle) driven_ = true;
        // Once the clutch has held, it may roll slower than at idle. Until then, and with gas, idle control pulls as hard as ever.
        if (!coasting) creeping_ = false;
        else if (together_ && wheels >= kGotGoing * creep * idle) creeping_ = true;
        const float rest = creeping_ ? creep * idle : idle;
        const float idle_torque = !driven_ ? kIdleTorque : speed_ < kGiveUp * rest ? 0.0f : kLugTorque;
        const float control = idle_torque * in.peak_torque * std::clamp((1.03f * rest - speed_) / (0.12f * rest), 0.0f, 1.0f);
        float help = 0.0f;
        // A truck pulls away with a slipping clutch, or its torque in first gear spins the tyres at any gas. A clutch button
        // cannot be let out that gently, so with gas there is always help. Without gas it still stalls.
        const bool heavy = config.inertia > kHeavy;
        // A foot off the gas for a moment is no launch without gas (recorded: blips, each lift threw a truck forward).
        gas_ = std::max(std::clamp(in.throttle, 0.0f, 1.0f), gas_ - dt / kGasMemory);
        if (config.assist || heavy) {
            const float from = std::max(config.assist_throttle, 0.01f);
            help = std::clamp(config.assist && revved_ > 0.0f ? 1.0f : ((heavy ? gas_ : in.throttle) - from) / from, 0.0f, 1.0f);
            revved_ = together_ ? 0.0f : revved_ - dt;
            // A car that rolls already keeps rolling at idle, without gas, until it has almost stopped.
            if (help > 0.5f && wheels > kPulledAway * idle) rolling_ = moved_ = true;
            if (wheels < kRolling * idle) rolling_ = false;
            if (rolling_ && config.assist) help = 1.0f;
        }
        if (help > 0.3f) doomed_ = false; // gas in time saves it
        const float torque = combustion + (doomed_ ? 0.0f : control);

        // What the clutch can hold; the driveline winds up first, so it does not arrive at once. More revs, faster.
        const float holds = travel * std::sqrt(travel) * kGrip * in.peak_torque;
        grip_ = std::min(holds, grip_ + in.peak_torque * std::max(1.0f, speed_ / idle) * dt / kWindUp);
        float carried = grip_;
        // A car that rolls along needs little slip, whatever the gear, and off the gas it goes on at idle with help. Trucks always slip.
        const float mercy = heavy || (coasting && rolling_) ? 1.0f
            : std::max(std::clamp(in.mercy, 0.0f, 1.0f), std::clamp((wheels / idle - kRollsAlong) / 0.3f, 0.0f, 1.0f));
        if (help > 0.0f) {
            // The revs settle here: without gas just below idle, where idle control pulls; higher with more gas.
            // From a standstill the engine bogs further down first, and recovers as the car gets going.
            const float settle = idle * (0.92f * rest / idle - kBog * std::max(0.0f, 1.0f - wheels / (0.4f * idle)) +
                0.4f * std::clamp(in.throttle, 0.0f, 1.0f));
            const float share = std::clamp((speed_ - settle) / (0.25f * idle) + 1.0f, 0.0f, 1.0f);
            const float spare = std::max(0.0f, speed_ - settle) / to_rpm / kSpareTime;
            const float bearable = std::max(torque, 0.0f) * share + spare;
            if (bearable < carried) carried += (bearable - carried) * help * mercy;
        } else {
            // Nobody helps, but a button cannot be eased as a pedal is: deep in the bog a foot on the gas also gives the clutch
            // a little back. It costs revs and time, not the engine (recorded: an old sedan died at a quarter of the gas).
            const float foot = std::clamp((in.throttle - kFootFrom) / kFootOver, 0.0f, 1.0f);
            const float deep = std::clamp((kFootAt * idle - speed_) / (0.2f * idle), 0.0f, 1.0f);
            const float bearable = 0.7f * std::max(torque, 0.0f);
            if (bearable < carried) carried += (bearable - carried) * foot * deep * mercy;
        }

        // With gas the tyres are the other limit.
        const bool road_known = in.road_rpm >= 0.0f;
        const float may_spin = power_spin(idle, in.max_rpm, pedal, speed_) + kRollSpin * std::max(in.road_rpm, 0.0f);
        const float excess = std::max(0.0f, in.driven_rpm) - in.road_rpm;
        if (road_known && !in.against && !heavy && in.throttle > config.assist_throttle) carried *= tyres_.update(excess, may_spin, dt);
        else tyres_.release();

        const bool gas = in.throttle > config.assist_throttle;
        // Faster than an engine dies at, the car has pulled away: lifting off is no dropped clutch any more.
        if (gas && road_known && !in.against && in.road_rpm > kStallSpeed * idle) moved_ = true;
        // Dropped at a standstill, without gas: it throws the car forward and dies, whatever idle control tries. With gas it
        // may die too, but only as fast as the clutch really drags it down (recorded: half gas kicked with the lurch's 2 g).
        if (gas) doomed_ = false;
        // Nor is a dip in the gas a dropped clutch: such an engine only dies if it is really dragged down.
        if (config.stalling && !gas && gas_ <= config.assist_throttle && help <= 0.3f && !together_ && !moved_ && carried > 0.3f * in.peak_torque)
            doomed_ = true;

        // Wheels that spin at idle under a slow car are no launch yet: the game's engine makes little there, just what such
        // tyres eat (recorded: 2 s at 800 rpm and full gas).
        const bool low = gas && !heavy && road_known && !in.against && in.road_rpm < idle && wheels >= idle && wheels < kClearOfIdle * idle;

        float passed; // to the wheels, positive drives the car
        const float free = speed_ + torque * to_rpm * dt;
        const float pull = carried * to_rpm * dt;
        // The car has got going before the engine died: the wheels turn it now. Without gas the
        // car itself, as a hard lurch makes the game's clutch snap the tyres onto its own idling engine for a step
        // (recorded: every third).
        const float going = !gas && road_known ? std::min(wheels, in.road_rpm) : wheels;
        if (doomed_ && going >= idle && free - wheels <= pull) doomed_ = false;
        if (doomed_) {
            // It throws the car forward, but not up to the speed at which it would run again (recorded: a light bike, every time).
            const float room = std::clamp((kLurchTo * idle - going) / (0.3f * idle), 0.0f, 1.0f);
            passed = carried * room * (heavy ? 1.0f : std::max(config.lurch, 1.0f)); // a truck needs no more to spin its tyres
            speed_ = free - pull * kLurchFall;
        } else if (std::fabs(free - wheels) <= pull ||
            // Slipped for the player it passes no more than the engine makes, and would never quite close.
            (help > 0.0f && wheels >= idle && grip_ > torque && std::fabs(free - wheels) < 0.03f * idle)) {
            // The clutch holds: both turn together, and the car gets what the engine makes, plus its momentum.
            passed = dt > 0.0f ? std::clamp((free - wheels) / (to_rpm * dt), -carried, carried) : 0.0f;
            speed_ = wheels;
            // Turning as one neither gets away from idle: the engine keeps a little for itself and leads the wheels up.
            if (low && torque > 0.0f && free > wheels) {
                passed = std::min(carried, kLowShare * torque);
                speed_ = std::max(wheels, free - passed * to_rpm * dt);
            }
            together_ = true;
        } else {
            passed = free > wheels ? carried : -carried;
            speed_ = free - (free > wheels ? pull : -pull);
            together_ = false;
        }
        // The game's light wheels jump past the engine in every other step. With gas the clutch leaves them to the road, or it brakes the car
        // harder than the engine drives it (recorded: 7 km/h for 2 s at half gas). Only the car itself may pull the engine up.
        // The game's clutch goes by the engine as it was before this step: behind the wheels, even a push would brake them.
        const bool behind = in.engine_rpm < wheels - kBehind * idle;
        if (gas && !in.against && road_known && excess > 0.0f && (passed < 0.0f || behind)) {
            passed = 0.0f;
            speed_ = std::max(free, std::min(speed_, in.road_rpm));
        }
        speed_ = std::clamp(speed_, 0.0f, in.max_rpm);

        const float stall = kStallSpeed * idle;
        if (speed_ < stall) {
            if (config.stalling) {
                dead_ = true;
                return {true, false, true, 0.0f, speed_, idle};
            }
            speed_ = stall;
        }
        // Wheels that spin are not a truck that has got going. The game's engine is light: given back now, all that the
        // heavy flywheel holds would be gone once the tyres grip again (recorded: 2177 to 711 rpm in 0.05 s).
        // In a car it only means that the clutch has more to do, unless the player wants them to spin.
        const bool spinning = road_known && in.road_rpm < idle && (heavy || excess > may_spin);
        // Nor is a car that still rolls the other way: its launch would begin anew as soon as the tyres grip.
        if (together_ && wheels >= (coasting ? kHandBack : 1.0f) * idle && !spinning && !low && !in.against) {
            release();
            return {false, true, false, 0.0f, wheels, idle};
        }
        // The game's engine is never below idle, so below that its clutch can only push, not drag.
        const float shown = std::max(speed_, idle);
        const float engagement = passed <= 0.0f && shown > wheels ? 0.0f
            : std::fabs(passed) / (kGameClutch * in.peak_torque);
        return {true, false, false, std::min(engagement, kMaxEngagement), speed_, rest};
    }

    void release() { *this = LaunchEngine{}; }
    [[nodiscard]] bool active() const noexcept { return active_; }

private:
    static constexpr float kRpmPerRadian = 9.5493f;
    static constexpr float kIdleTorque = 0.15f;  // idle control, of the peak torque: enough to creep
    static constexpr float kLugTorque = 0.08f;  // the same once the car has got going: a strong car idles up about 14 %
    static constexpr float kGiveUp = 0.7f;      // of idle: dragged below this it is not caught any more
    static constexpr float kGotGoing = 0.9f;    // of idle, turning with the wheels
    static constexpr float kTakeOver = 1.05f;   // of idle, and
    static constexpr float kHandBack = 1.1f;    // back to the game's engine
    static constexpr float kClearOfIdle = 1.5f; // of idle, at wheels that spin
    static constexpr float kLowShare = 0.8f;    // of the engine's torque, that they get until then
    static constexpr float kTurnsWith = 0.1f;   // of idle, between engine and wheels
    static constexpr float kBehind = 0.005f;    // of idle, more than rounding
    static constexpr float kPedalUp = 0.99f;
    static constexpr float kPedalTorque = 0.6f;  // of the peak torque, at full gas: cars really make more
    static constexpr float kDrag = 0.03f;        // of the peak torque, that the engine itself eats
    static constexpr float kGrip = 1.3f;         // of the peak torque, with the pedal up
    static constexpr float kWindUp = 0.6f;       // seconds for the peak torque to build up at idle
    static constexpr float kRevved = 1.3f;       // of idle: letting go above this is as good as giving gas
    static constexpr float kRolling = 0.12f;     // of idle, at the wheels: 0.3 m/s in a usual first gear
    static constexpr float kPulledAway = 0.25f;  // the same, for a car that was started with gas
    static constexpr float kRevvedTime = 4.0f;   // for so many seconds
    static constexpr float kLurchFall = 0.5f;    // a stalling engine slows this much gentler, or the jump is over at once
    static constexpr float kBog = 0.14f;         // of idle
    static constexpr float kFootFrom = 0.1f, kFootOver = 0.025f; // of the gas: a held 0.13 must do (recorded)
    static constexpr float kFootAt = 0.9f;       // of idle
    static constexpr float kRollsAlong = 0.5f;   // of idle, at the wheels: from here on any gear gets help again
    static constexpr float kRollSpin = 0.1f;     // of the road's speed, on top
    static constexpr float kLurchTo = 0.75f;     // of idle, at the road: as fast as a stalling engine throws the car
    static constexpr float kSpareTime = 0.15f;   // seconds in which the assist spends spare revs
    static constexpr float kHeavy = 1.0f;        // kg m2: flywheels of trucks, no car comes near
    static constexpr float kGasMemory = 0.4f;    // seconds until full gas is forgotten
    static constexpr float kStallSpeed = 0.5f;   // of idle
    static constexpr float kGameClutch = 0.85f;  // measured: the game's clutch at full engagement, of the peak torque
    static constexpr float kMaxEngagement = 2.5f;

    bool active_{}, dead_{};
    bool together_{}; // the clutch holds
    bool doomed_{};   // the engine is stalling
    bool rolling_{};
    bool moved_{};    // it has rolled since the clutch began to bite: no jump when it stalls
    bool driven_{};   // without help: it has got going, and is off the gas
    bool creeping_{}; // it rolls along off the gas, with or without help
    float revved_{};
    float gas_{};     // the throttle, falling slowly
    float speed_{};
    float grip_{};
    TyreGrip tyres_;
};

} // namespace trans
