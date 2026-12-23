#pragma once

// A transparent, click-through, topmost window kept over the game window, drawn with its own
// D3D11 device and Dear ImGui. It never touches VODKA's renderer. Needs the game in windowed
// or borderless mode. Shows the gear HUD, and the setup panel (F8) that becomes interactive.
namespace overlay {

bool start();
void stop();

[[nodiscard]] bool panel_open() noexcept;
void set_panel_open(bool open) noexcept;

} // namespace overlay
