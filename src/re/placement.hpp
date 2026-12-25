#pragma once

#include <cmath>

// Finds where the game keeps the car's position, for recordings: its velocity leaves out part of the movement.
// Pure logic, unit tested.
namespace re {

struct Point {
    float x{}, y{}, z{};
};

// Whether these 16 floats are the placement of something that looks along `forward`: right, forward, up and position,
// each with a fourth value that does not count.
inline bool is_placement(const float (&m)[16], const Point& forward) {
    const auto dot = [&m](int a, int b) { return m[a] * m[b] + m[a + 1] * m[b + 1] + m[a + 2] * m[b + 2]; };
    const auto close = [](float value, float wanted) { return std::fabs(value - wanted) < 1e-3f; }; // false for NaN
    if (!close(m[4], forward.x) || !close(m[5], forward.y) || !close(m[6], forward.z)) return false;
    for (const int row : {0, 4, 8}) if (!close(dot(row, row), 1.0f)) return false;
    if (!close(dot(0, 4), 0.0f) || !close(dot(0, 8), 0.0f) || !close(dot(4, 8), 0.0f)) return false;
    // A bare rotation has no position; the map ends well before 100 km.
    const float reach = std::fabs(m[12]) + std::fabs(m[13]) + std::fabs(m[14]);
    return reach > 1.0f && reach < 1e5f;
}

} // namespace re
