#pragma once

// Whether the player is in the world or in a menu. No native is known for the pause menu in this
// build, but the game's physics stand still while it is open (see pause_gate.hpp): the hooks
// report when each part of the game last ran. Safe to call from any thread.
namespace game_state {

void physics_stepped() noexcept; // any simulated vehicle, from the physics threads
void ticked() noexcept;          // the game's script update

// The pause menu (map, settings, ...) or a loading screen is up. Also true on foot with no moving
// vehicle anywhere near, since only vehicles report physics.
[[nodiscard]] bool paused() noexcept;

} // namespace game_state
