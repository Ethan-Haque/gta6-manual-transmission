#pragma once

#include <algorithm>

// How much wider the window shows the frame than it is drawn, 1 for not at all: a 16:9 frame in a 21:9 window
// is 1.35. Pure logic, unit tested.
namespace stretch {

inline float factor(float frame_width, float frame_height, float window_width, float window_height) {
    if (frame_width <= 0.0f || frame_height <= 0.0f || window_width <= 0.0f || window_height <= 0.0f) return 1.0f;
    const float wider = (window_width / window_height) / (frame_width / frame_height);
    if (wider > 0.99f && wider < 1.01f) return 1.0f; // rounding
    return std::clamp(wider, 0.4f, 2.5f);
}

} // namespace stretch
