#pragma once

#include "trans/gear_hold.hpp"
#include "trans/gearbox.hpp"

#include <algorithm>
#include <cmath>

// Vehicles whose clutch the game never steps, a crane for one. Pure logic, unit tested.
//
// Nothing is known of their engine, and the game's own gearbox and speed limit stay in charge. The gears only take the gas away
// as the vehicle gets too fast for them.
namespace trans {

constexpr int kLimitedGears = 4; // when the vehicle does not tell

// Forward gears by the game's own count and the index of reverse in it, -1 for none.
inline int limited_gears(int count, int reverse) {
    const int gears = forward_gears(count, reverse);
    return gears >= 1 && gears <= kMaxGears ? gears : kLimitedGears;
}

// `estimate` is the game's, m/s; it knows nothing above 134.
inline float limited_top_speed(float estimate, float fallback) {
    return estimate >= 1.0f && estimate <= 140.0f ? estimate : fallback; // the fallback for NaN too
}

// The fastest a gear goes, m/s. 0: no limit of ours. Top gear has only the game's, as the estimate may be too low.
inline float gear_cap(float top_speed, int gear, int gears) {
    if (!std::isfinite(top_speed) || !(top_speed > 0.0f) || gears < 1 || gear == kNeutral || gear >= gears) return 0.0f;
    return top_speed * static_cast<float>(gear == kReverse ? 1 : gear) / static_cast<float>(gears);
}

// How much of the gas is left, 0..1. `along` is the speed in the direction of the gear: against it the engine may always pull.
inline float cap_drive(float along, float cap) {
    constexpr float kFrom = 0.92f; // of the cap
    if (!std::isfinite(along) || !(cap > 0.0f)) return 1.0f;
    return std::clamp((cap - along) / ((1.0f - kFrom) * cap), 0.0f, 1.0f);
}

} // namespace trans
