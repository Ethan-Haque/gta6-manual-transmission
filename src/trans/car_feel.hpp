#pragma once

#include <algorithm>
#include <cmath>

// Engines differ from car to car: a big one is heavier and revs up more lazily. Pure logic, unit tested.
// Meant to be subtle between cars: the settings stay what the player chose, for a car like the reference.
namespace trans {

struct CarFeel {
    float inertia{1.0f};  // all are factors on the settings
    float rev_time{1.0f}; // up
    float fall_time{1.0f};
};

constexpr float kReferenceTorque = 386.0f; // Nm, of the car the settings were tuned on
constexpr float kReferenceRpm = 7100.0f;

inline CarFeel car_feel(float peak_torque, float max_rpm) {
    if (!std::isfinite(peak_torque) || !std::isfinite(max_rpm) || !(peak_torque > 1.0f) || !(max_rpm > 1000.0f)) return {};
    const float torque = peak_torque / kReferenceTorque;
    // A truck's engine makes up for its low revs with a flywheel many times as heavy (a semi's is about 3 kg m2). With a
    // car's it would hold so little energy that the clutch kills it before the truck moves, whatever the gas.
    // Its revs also fall slowly, a semi's over about 1.9 s (2.5 felt slow): wait for them between gears. No car turns as slowly as that.
    const float rev_time = std::clamp(std::pow(torque, 0.25f) * std::sqrt(kReferenceRpm / max_rpm), 0.8f, 1.5f);
    return {std::clamp(std::sqrt(torque) * std::pow(kReferenceRpm / max_rpm, 1.5f), 0.6f, 15.0f),
        rev_time, rev_time * std::clamp(4000.0f / max_rpm, 1.0f, 1.4f)};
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
