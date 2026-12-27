#pragma once

#include <algorithm>
#include <cmath>

// How much the engine holds the car back off the gas. Pure logic, unit tested.
//
// The game's engines drag with 0.0042 Nm per rpm: a supercar's 575 Nm engine with 33 Nm at 8000 rpm (recorded). The gears multiply that,
// but at 60 km/h first gear then slows the car by about 0.1 g and fifth by 0.01 g, and nobody feels a difference. A real engine drags with
// a fifth of its torque or so. This is the part that is missing.
namespace trans {

constexpr float kEngineBrakeShare = 0.15f; // of the peak torque, at maximum revs, on top of the game's

struct EngineBrakeInput {
    bool coupled{};      // the engine runs, and the clutch holds it to the wheels
    float full{};        // Nm at maximum revs, 0: as the game
    float throttle{};    // the player's, 0..1
    float engine_rpm{};
    float idle_rpm{};
    float max_rpm{};
    float wheel_rpm{};   // engine speed the driven wheels ask for
    float road_rpm{};    // and the road, 0 when it is not known
    float slide{};       // SlideAmount: a drift has rules of its own, see SlideEngine
    float dt{};
};

class EngineBrake {
public:
    // Torque to add to the engine's, Nm: 0 or negative.
    float update(const EngineBrakeInput& in) {
        const float sum = in.full + in.throttle + in.engine_rpm + in.idle_rpm + in.max_rpm + in.wheel_rpm + in.road_rpm + in.slide + in.dt;
        const float from = kFromIdle * in.idle_rpm; // rolling along at idle, pulling away and stalling stay as they are
        if (!std::isfinite(sum) || !in.coupled || !(in.full > 0.0f) || !(in.idle_rpm > 0.0f) || !(in.max_rpm > from)) {
            release();
            return 0.0f;
        }
        const float revs = std::clamp((in.engine_rpm - from) / (in.max_rpm - from), 0.0f, 1.0f);
        const float lifted = 1.0f - std::clamp(in.throttle / kGone, 0.0f, 1.0f);
        const float dt = std::clamp(in.dt, 0.0f, 0.05f);
        eased_ = std::min(lifted, eased_ + dt / kEaseIn); // gas ends it at once
        // Tyres that already drag behind the road are not asked for more, or they would lock.
        const float road = std::fabs(in.road_rpm);
        const float behind = road > 0.0f ? 1.0f - std::fabs(in.wheel_rpm) / road : 0.0f;
        const float grip = 1.0f - std::clamp((behind - kSlipFrom) / (kSlipFull - kSlipFrom), 0.0f, 1.0f);
        return -in.full * revs * eased_ * grip * (1.0f - std::clamp(in.slide, 0.0f, 1.0f));
    }

    void release() noexcept { eased_ = 0.0f; }

private:
    static constexpr float kFromIdle = 1.5f;
    static constexpr float kGone = 0.2f;    // throttle
    static constexpr float kEaseIn = 0.15f; // seconds
    static constexpr float kSlipFrom = 0.06f, kSlipFull = 0.12f; // of the road's speed
    float eased_{};
};

} // namespace trans
