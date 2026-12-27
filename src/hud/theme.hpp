#pragma once

#include <imgui.h>

// Shared look of the HUD, menu and status card: white and grey on dark glass, red only for the
// redline, the shift point, a stall and other problems. The other colours only light up the gauge after a
// downshift.
namespace theme {

constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kGrey = IM_COL32(178, 182, 188, 255);
constexpr ImU32 kRed = IM_COL32(255, 69, 64, 255);
constexpr ImU32 kMatched = IM_COL32(40, 230, 120, 255);
constexpr ImU32 kRevsLow = IM_COL32(50, 140, 255, 255);
constexpr ImU32 kRevsHigh = IM_COL32(255, 145, 20, 255);
constexpr ImU32 kCream = IM_COL32(242, 232, 208, 255);  // the Classic gauge
constexpr ImU32 kNeedle = IM_COL32(255, 92, 48, 255);   // the same
constexpr ImU32 kGlass = IM_COL32(12, 13, 15, 178);

// Text sizes are baked for the current window, so each is drawn 1:1 and stays sharp.
struct Fonts {
    ImFont* body{};    // status card
    ImFont* heading{}; // status card
    ImFont* gear{};    // HUD: digits, N, R and ? only
    ImFont* speed{};   // HUD
    ImFont* label{};   // HUD
    ImFont* notice{};  // HUD
    ImFont* menu_title{};
    ImFont* menu{};
    ImFont* menu_small{};
};
[[nodiscard]] const Fonts& fonts() noexcept;

[[nodiscard]] float hud_scale(float screen_height, float user_scale) noexcept;
[[nodiscard]] float panel_scale(float screen_height) noexcept;

// Reloads the fonts and the ImGui style when the window height or HUD scale changed. Call it
// between frames; true means the renderer must recreate its font texture.
bool update(float screen_height, float user_scale);

} // namespace theme
