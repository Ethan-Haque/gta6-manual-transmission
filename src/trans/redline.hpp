#pragma once

#include <algorithm>
#include <cmath>

// Where the red of a car's own dial begins, as a share of the most its engine can turn. Pure logic, unit tested.
// The game lets engines turn well past the red: the '85 Futo's dial is red from 5500 rpm, its engine reaches 7100.
namespace trans {

constexpr float kUsualRedline = 0.9f; // for a car whose dial is not known
constexpr float kLowestRedline = 0.6f;
constexpr float kHighestRedline = 0.99f; // the limiter holds some engines just short of all they can turn

// 0 when it is not known, or no redline at all. Many dials turn red only beyond what the engine can turn: then it is all of its range.
inline float redline_share(float redline_rpm, float max_rpm) {
    if (!std::isfinite(redline_rpm) || !std::isfinite(max_rpm) || !(max_rpm > 0.0f)) return 0.0f;
    const float share = redline_rpm / max_rpm;
    return share >= kLowestRedline ? std::min(share, kHighestRedline) : 0.0f;
}

// For the gauge and the shift light. `set` is shift_light_rpm: a player who has changed it wants it in every car.
inline float shift_point(float own, float set) { return own > 0.0f && set == kUsualRedline ? own : set; }

} // namespace trans
