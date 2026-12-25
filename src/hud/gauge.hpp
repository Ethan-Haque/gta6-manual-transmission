#pragma once

#include "config.hpp"
#include "mod.hpp"

// The driving HUD: a round tachometer with the gear and speed inside it.
namespace gauge {

struct Animation {
    float rpm{-1.0f}; // needle position, eased towards the real one; negative before the first frame
    float shown{};    // 0 hidden .. 1 visible
    float aside{};    // moved left for a menu of the game, for a screen 1080 high
    mod::HudState last; // still drawn while it fades out
};

struct Place { float x, y, radius; }; // centre
Place place(const Config& config, float aside = 0.0f);

// True while something is on screen.
bool draw(const mod::HudState& hud, const Config& config, Animation& animation);

} // namespace gauge
