#pragma once

#include <imgui.h>

#include <string>

// Pictures of keys, mouse and controller buttons, drawn from shapes. A line of text has them as their names of mt.ini in
// brackets: "Hold [PAD_LB]". Controller buttons look as on the one in use, see keys::use_playstation_names.
namespace glyphs {

struct Style {
    ImFont* font{};      // of the words
    ImFont* small{};     // on the keys
    float height{};      // of a key
    float alpha{1.0f};
    bool on_light{};     // dark on a light background
};

float width(const std::string& line, const Style& style);
void draw(ImDrawList* draw, float x, float centre_y, const std::string& line, const Style& style);

} // namespace glyphs
