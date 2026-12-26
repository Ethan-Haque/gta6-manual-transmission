#pragma once

#include "config.hpp"
#include "mod.hpp"

#include <imgui.h>

// The looks of the gauge. Each draws the same things within the same circle.
namespace gauge {

constexpr float kRadius = 112.0f; // of that circle, in units of Frame::s

// Everything here has been eased already, see gauge.cpp.
struct Frame {
    ImDrawList* draw{};
    ImVec2 c;            // centre
    float s{};           // pixels per unit
    float rpm{};         // 0..1
    float needle{};      // the same, with the swing of a real needle
    float redline{};     // 0..1
    float max_rpm{};     // negative when unknown
    float power{};       // 1, lower with a dead engine
    ImU32 live{};        // colour of the revs: white, red at the shift point
    float warmth{};      // 0..1, how red that is
    float shift{};       // 0..1: at the shift point
    float engagement{};
    struct { float at{}, shown{}, filled{}; } marker; // revs to match
    struct { ImU32 color{}; float light{}, ripple{-1.0f}; } match; // of the last shift; ripple 0..1, negative for none
    const char* gear{};
    const char* gear_before{};
    float gear_turn{1.0f}; // 0..1 from the old gear to the new one
    float gear_way{1.0f};  // 1 upshift, -1 downshift
    const char* speed{};
    const char* unit{};
    bool mapped{};
    float stalled{};     // 0..1
    bool lamp{};         // the handbrake is known
    float handbrake{};   // 0..1
    float left{}, right{}; // how bright the indicators are, 0..1
};

void draw_look(GaugeLook look, const Frame& frame);
float top_of(GaugeLook look); // above the centre, in units

ImU32 fade(ImU32 color, float alpha);
ImU32 mix(ImU32 from, ImU32 to, float t);

} // namespace gauge
