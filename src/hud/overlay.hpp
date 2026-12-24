#pragma once

// What the mod draws in the game's frame: the gauge, the in-game menu, tips, and the developer
// panel. Runs on whichever thread presents the frame.
namespace overlay {

bool start(); // once the game runs, see renderer::install
bool stop();  // false: keep the DLL loaded

[[nodiscard]] bool panel_open() noexcept;
void toggle_panel() noexcept;

} // namespace overlay
