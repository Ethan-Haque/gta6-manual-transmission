#pragma once

#include <algorithm>

// Keeps the gauge clear of what the game shows in the bottom right corner. Pure logic, unit tested.
namespace corner {

// What stays empty on each side when the game keeps its menus in the middle 16:9 of a wider frame. `stretch` is how much
// wider the window shows the frame (stretch.hpp).
inline float side(float frame_width, float frame_height, float stretch) {
    return std::max(0.0f, (frame_width - frame_height * 16.0f / 9.0f) * 0.5f) * stretch;
}

struct Span { float left, right; };

// How far the gauge has to move left to be `gap` clear of the menu, negative for right, 0 if it is not in its way.
// It takes the shorter way, but to the right only if it stays on the screen.
inline float dodge(Span gauge, Span menu, float gap, float screen_width) {
    const float left = gauge.right + gap - menu.left, right = menu.right + gap - gauge.left;
    if (left <= 0.0f || right <= 0.0f) return 0.0f;
    return right < left && gauge.right + right <= screen_width ? -right : left;
}

} // namespace corner
