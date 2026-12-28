#pragma once

#include <algorithm>
#include <cmath>

// Keeping a drift alive off the gas. Pure logic, unit tested.
//
// The game's engine has hardly any flywheel: lifting off in a slide, the revs and the spin of the wheels are gone
// in 0.3 s, the rear grips and the car straightens. While it slides, the engine here has a speed of its own that
// falls slower, and the clutch carries that to the wheels.
namespace trans {

constexpr float kSlideFrom = 8.0f, kSlideFull = 20.0f; // degrees between where the car points and where it goes
constexpr float kSlideMinSpeed = 3.0f;                 // m/s
constexpr float kSlideLinger = 0.4f;                   // seconds: a change of direction passes through straight

// How much the car slides, 0..1.
class SlideAmount {
public:
    // Speeds along the car's own axes, m/s. With the handbrake pulled the player wants a slide, before the car has come round.
    float update(float sideways, float forward, bool forward_gear, float dt, bool handbrake = false) {
        if (!std::isfinite(sideways + forward + dt) || !forward_gear) return amount_ = 0.0f;
        float now = 0.0f;
        if (forward > 0.0f && std::hypot(sideways, forward) >= kSlideMinSpeed) {
            const float angle = std::atan2(std::fabs(sideways), forward) * 57.29578f;
            const float x = std::clamp((angle - kSlideFrom) / (kSlideFull - kSlideFrom), 0.0f, 1.0f);
            now = handbrake ? 1.0f : x * x * (3.0f - 2.0f * x);
        }
        return amount_ = std::max(now, amount_ - std::max(dt, 0.0f) / kSlideLinger);
    }

private:
    float amount_{};
};

struct SlideInput {
    float slide{};      // SlideAmount
    float momentum{};   // the player's setting: 0 off .. 1
    float engagement{}; // pedal: 0 pressed .. 1 released
    float throttle{};   // the player's, 0..1
    float engine_throttle{}; // what the game's engine makes of it, a few steps later
    bool braking{};     // foot brake or handbrake: the player wants the wheels slower
    bool joined{};      // engine and wheels turn together
    float engine_rpm{};
    float wheel_rpm{};  // engine speed the driven wheels ask for
    float car_rpm{};    // and the road speed
    float max_rpm{};
    float dt{};
};

struct SlideOutput {
    bool active{};      // false: the game's engine and the normal clutch are in charge
    bool ended{};       // it was active until now, and the pedal is still up
    float engagement{}; // to give the game
    float rpm{};        // simulated engine speed
};

class SlideEngine {
public:
    SlideOutput update(const SlideInput& in) {
        const float sum = in.slide + in.momentum + in.engagement + in.throttle + in.engine_throttle + in.engine_rpm + in.wheel_rpm + in.car_rpm +
            in.max_rpm + in.dt;
        const bool pedal_up = in.engagement >= 0.99f;
        const float help = std::clamp(in.slide, 0.0f, 1.0f) * std::clamp(in.momentum, 0.0f, 1.0f);
        const float car = std::fabs(in.car_rpm);
        const float dt = std::clamp(in.dt, 0.0f, 0.05f);
        bool on = std::isfinite(sum) && in.max_rpm > 0.0f && pedal_up && help > 0.0f && !in.braking;
        // Real gas takes over, but not before the game's engine pulls: the revs would drop in between.
        waited_ = in.throttle >= kTakeOver ? waited_ + dt : 0.0f;
        if (in.throttle >= kTakeOver && (in.engine_throttle >= kTakeOver || waited_ > kLongestWait)) on = false;
        if (on && !active_) {
            on = in.throttle <= kThrottleOff && in.joined && std::min(in.engine_rpm, in.wheel_rpm) > car + kStartSpin * in.max_rpm;
            speed_ = in.engine_rpm;
        }
        if (on) {
            // A little gas slows the fall further.
            const float gas = std::clamp(in.throttle / kTakeOver, 0.0f, 1.0f);
            speed_ = std::min(speed_, in.max_rpm) - fall(help) * (1.0f - gas) * dt;
            on = speed_ > car + kEndSpin * in.max_rpm;
        }
        if (!on) {
            const bool ended = active_ && pedal_up;
            release();
            return {false, ended, 0.0f, 0.0f};
        }
        active_ = true;
        // Hold the wheels at the engine's speed, harder the more the tyres pull them away from it.
        const float gap = std::fabs(speed_ - in.wheel_rpm) / (kFullGap * in.max_rpm);
        return {true, false, std::clamp(1.0f + gap * (kMaxGrip - 1.0f), 1.0f, kMaxGrip), speed_};
    }

    void release() { *this = SlideEngine{}; }

    // Rpm per second off the gas: from what the game does by itself (0) down to a heavy flywheel (1).
    static float fall(float help) { return kGameFall * std::pow(kSlowest / kGameFall, help); }

private:
    static constexpr float kThrottleOff = 0.05f;
    static constexpr float kTakeOver = 0.4f;     // throttle
    static constexpr float kLongestWait = 0.1f;  // seconds; the game takes about 0.03
    static constexpr float kGameFall = 15000.0f; // measured in a slide: 15000 to 20000
    static constexpr float kSlowest = 2500.0f;
    static constexpr float kStartSpin = 0.1f; // of the maximum engine speed, above the road speed
    static constexpr float kEndSpin = 0.03f;
    static constexpr float kFullGap = 0.05f;
    static constexpr float kMaxGrip = 2.5f;

    bool active_{};
    float speed_{};
    float waited_{};
};

} // namespace trans
