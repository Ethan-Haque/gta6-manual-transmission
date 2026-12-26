#pragma once

#include "trans/character.hpp"

#include <algorithm>
#include <cmath>

// How the engine, clutch and gearbox of this car differ from what is set. Pure logic, unit tested.
// The settings stay what the player chose; each car then does it in its own way (character.hpp).
namespace trans {

struct CarFeel {
    // All are factors on the settings.
    float inertia{1.0f};
    float rev_time{1.0f};  // up
    float fall_time{1.0f};
    float grab{1.0f};
    float drag{1.0f};
    float kick{1.0f};
    float lever{};         // seconds
};

constexpr float kReferenceTorque = 386.0f; // Nm, of the car the settings were tuned on
constexpr float kReferenceRpm = 7100.0f;
constexpr float kUsualRise = 0.5f, kUsualFall = 0.9f, kUsualInertia = 0.3f; // the settings as they come

inline CarFeel car_feel(Kind kind, float peak_torque, float max_rpm) {
    const auto& c = character(kind);
    CarFeel feel{1.0f, 1.0f, 1.0f, c.grab, c.drag, c.kick, c.lever};
    if (kind == Kind::Electric) return feel;
    const bool known = std::isfinite(peak_torque) && std::isfinite(max_rpm) && peak_torque > 1.0f && max_rpm > 1000.0f;
    if (kind == Kind::Truck) {
        if (!known) return feel;
        // A truck's engine makes up for its low revs with a flywheel many times as heavy (a semi's is about 3 kg m2). With a
        // car's it would hold so little energy that the clutch kills it before the truck moves, whatever the gas.
        // Its revs also fall slowly, a semi's over about 1.9 s (2.5 felt slow): wait for them between gears. No car turns as slowly as that.
        const float torque = peak_torque / kReferenceTorque;
        feel.rev_time = std::clamp(std::pow(torque, 0.25f) * std::sqrt(kReferenceRpm / max_rpm), 0.8f, 1.5f);
        feel.fall_time = feel.rev_time * std::clamp(4000.0f / max_rpm, 1.0f, 1.4f);
        feel.inertia = std::clamp(std::sqrt(torque) * std::pow(kReferenceRpm / max_rpm, 1.5f), 0.6f, 15.0f);
        return feel;
    }
    // Among cars of one kind a bigger engine is a little lazier, a smaller one livelier.
    const float size = known ? std::clamp(std::pow(peak_torque / c.torque, 0.25f) * std::sqrt(c.max_rpm / max_rpm), 0.85f, 1.15f) : 1.0f;
    feel.rev_time = c.rise / kUsualRise * size;
    feel.fall_time = c.fall / kUsualFall * size;
    feel.inertia = c.inertia / kUsualInertia * size * size;
    return feel;
}

// The peak torque of one car goes up and down while it drives (362 to 507 Nm in one recording), but its engine does not
// change weight: the highest seen counts.
class PeakTorque {
public:
    float update(float now) {
        if (std::isfinite(now)) highest_ = std::max(highest_, now);
        return highest_;
    }
    void reset() { highest_ = 0.0f; }

private:
    float highest_{};
};

} // namespace trans
