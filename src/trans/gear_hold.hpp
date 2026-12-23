#pragma once

// Holding a gear in the game's gearbox. Pure logic, unit tested.
namespace trans {

// The ratio to set this physics step. Between forward and reverse the game passes through 0 for one
// step (it treats that as no gear), so shaft speeds are never scaled by a negative factor.
inline float next_ratio(float current, float wanted) {
    return current * wanted < 0.0f ? 0.0f : wanted;
}

} // namespace trans
