#pragma once

#include <algorithm>

// How the player's clutch is combined with the game's own. Pure logic, unit tested.
namespace trans {

struct ClutchState {
    float raw{};    // the game's engagement before smoothing: 0 open .. 1 closed
    float smooth{}; // what its clutch torque uses
    float target{};
};

// The player can only open the clutch further than the game does: with the pedal up the game
// stays in charge (it slips the clutch when pulling away and during its shifts).
inline ClutchState limit_clutch(ClutchState game, float engagement) {
    if (!(engagement < 0.999f)) return game; // also NaN: leave the game alone
    engagement = std::max(0.0f, engagement);
    game.raw = std::min(game.raw, engagement);
    game.smooth = std::min(game.smooth, engagement);
    // The game cuts the throttle while target and engagement differ (it reads that as a shift).
    game.target = game.smooth;
    return game;
}

// The pedal is the clutch: the game no longer slips it when braking or pulling away.
inline ClutchState direct_clutch(ClutchState game, float engagement) {
    if (!(engagement >= 0.0f)) return game; // also NaN
    engagement = std::min(engagement, 1.0f);
    return {engagement, engagement, engagement};
}

} // namespace trans
