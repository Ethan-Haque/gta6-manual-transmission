#pragma once

#include "hud/gauge.hpp"
#include "mod.hpp"

// The player's pedals and shift buttons beside the gauge, for videos.
namespace inputs {

struct Animation {
    float shown{};    // 0 hidden .. 1 visible
    mod::Inputs last; // still drawn while it fades out
};

// Adds the room it takes to `gauge`. True while something is on screen.
bool draw(const mod::Inputs& inputs, gauge::Place& gauge, Animation& animation);

} // namespace inputs
