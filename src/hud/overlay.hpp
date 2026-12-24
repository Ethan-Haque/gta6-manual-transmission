#pragma once

// What the mod draws in the game's frame: the gauge, the in-game menu, tips, and the status
// card of a mapping or test. Runs on whichever thread presents the frame.
namespace overlay {

bool start(); // once the game runs, see renderer::install
bool stop();  // false: keep the DLL loaded

} // namespace overlay
