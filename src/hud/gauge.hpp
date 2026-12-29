#pragma once

#include "config.hpp"
#include "hud/gauge_looks.hpp"
#include "hud/motion.hpp"
#include "mod.hpp"

// The driving HUD: revs, gear and speed. How it moves is here, how it looks in gauge_looks.*.
namespace gauge {

struct Animation {
    float shown{};         // 0 hidden .. 1 visible
    float aside{};         // moved left for a menu of the game, negative for right, for a screen 1080 high
    float side{};          // what the game's menus leave empty at the right of the screen, see corner.hpp
    float beside{};        // taken on the left of the gauge, by the inputs and the lesson
    float rpm{};           // eased towards the real revs
    motion::Spring needle; // the same, with some swing
    motion::Marker marker; // the revs to match
    float warmth{};        // 0..1, how close to the shift point
    float shifting{};      // 0..1, at it
    float pulse{};         // 0..1, through one beat at the shift point
    float power{1.0f};     // brightness, lower with a dead engine
    float stalled{}, handbrake{};          // 0..1
    float left{}, right{};                 // the indicators, 0..1
    float blink{};                         // 0..1, through one flash of them
    float light{};                         // after a shift: how well the revs matched
    ImU32 match_color{};
    int gear_before{};                     // leaves while the new one comes in
    float gear_turn{1.0f};
    std::uint64_t vehicle{};
    float max_rpm{-1.0f};                  // of this vehicle, negative until known
    float unknown{};                       // seconds without it
    GaugeLook auto_look{GaugeLook::Modern};
    GaugeLook look{GaugeLook::Modern}, look_before{GaugeLook::Modern};
    float look_turn{1.0f};
    mod::HudState last;                    // still drawn while it fades out
};

struct Place {
    float x, y, radius;   // centre
    float left{}, right{}; // taken beside the gauge, by the inputs
};
Place place(const Config& config, float aside = 0.0f);

void update(const mod::HudState& hud, const Config& config, Animation& animation, float dt);
bool paint(const Config& config, const Animation& animation);
// Both. True while something is on screen.
bool draw(const mod::HudState& hud, const Config& config, Animation& animation);

} // namespace gauge
