#pragma once

// Holding a gear in the game's gearbox. Pure logic, unit tested.
namespace trans {

// The ratio to set this physics step. Between forward and reverse the game passes through 0 for one
// step (it treats that as no gear), so shaft speeds are never scaled by a negative factor.
inline float next_ratio(float current, float wanted) {
    return current * wanted < 0.0f ? 0.0f : wanted;
}

// The game numbers its gears from 0, and the forward ones follow reverse. A bike has no reverse (-1): its first gear is 0.
inline int gear_index(int gear, int reverse) { return reverse + gear; }
// The gear the game is told of. With a box of our own it may have fewer than ours, and it looks its gears up in a table.
inline int game_gear(int gear, int count) { return count > 0 && gear > count ? count : gear; }
inline int forward_gears(int count, int reverse) { return reverse >= -1 && reverse < count - 1 ? count - 1 - reverse : 0; }

} // namespace trans
