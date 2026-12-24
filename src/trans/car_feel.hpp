#pragma once

#include <algorithm>
#include <cmath>

// Engines differ from car to car: a big one is heavier and revs up more lazily. Pure logic, unit tested.
// Meant to be subtle: the settings stay what the player chose, for a car like the reference.
namespace trans {

struct CarFeel {
    float inertia{1.0f};  // both are factors on the settings
    float rev_time{1.0f};
};

constexpr float kReferenceTorque = 386.0f; // Nm, of the car the settings were tuned on
constexpr float kReferenceRpm = 7100.0f;

inline CarFeel car_feel(float peak_torque, float max_rpm) {
    if (!std::isfinite(peak_torque) || !std::isfinite(max_rpm) || !(peak_torque > 1.0f) || !(max_rpm > 1000.0f)) return {};
    const float torque = peak_torque / kReferenceTorque;
    return {std::clamp(std::sqrt(torque), 0.6f, 1.8f),
        std::clamp(std::pow(torque, 0.25f) * std::sqrt(kReferenceRpm / max_rpm), 0.8f, 1.5f)};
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
