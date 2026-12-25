#pragma once

#include "config.hpp"
#include "mod.hpp"

// The driving HUD: a round tachometer with the gear and speed inside it.
namespace gauge {

struct Animation {
    float rpm{-1.0f}; // needle position, eased towards the real one; negative before the first frame
    float shown{};    // 0 hidden .. 1 visible
    mod::HudState last; // still drawn while it fades out
};

struct Place { float x, y, radius; }; // centre
Place place(const Config& config);

// True while something is on screen.
bool draw(const mod::HudState& hud, const Config& config, Animation& animation);

} // namespace gauge
