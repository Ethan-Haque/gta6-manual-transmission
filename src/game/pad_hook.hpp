#pragma once

#include "dev/virtual_pad.hpp"
#include "input/pad_router.hpp"
#include "trans/pedals.hpp"

#include <cstdint>

// Under the runners the game reads every controller - and the keyboard, which most of them turn into
// a virtual pad - through GameInput. (Darner gives the game the keys themselves, see input/key_route.hpp.) This hooks IGameInputReading::GetGamepadState so the mod
// can see what the player pressed and change what the game gets: the pedals are routed for
// the manual box, and the buttons the mod uses are hidden from the game.
// On PengVIn the same is done with its pad callback (src/platform/pengvin/pad.cpp).
// Approach and addresses (Scarlett 1.0.2.1) adapted from GTA6Master's pad_filter.cpp (MIT).
namespace pad_hook {

// What the player pressed, before any change. Button bits are XINPUT_GAMEPAD_* masks.
struct RawPad {
    std::uint16_t buttons{};
    std::uint16_t layered{}; // of these, pressed while View was held: not for driving
    std::uint16_t passed{};  // what the game got, after all changes
    float left_trigger{};
    float right_trigger{};
    bool present{};       // the game read a pad within the last second
};

using input::Hidden;

// Windows only, before install(). Tequila's native mode reads the pads itself, and asks GameInput for the game's pad only while a mod
// has changed the game's import of GameInputCreate. install() then does that too.
void answer_through_import() noexcept;
// Call repeatedly (it probes every 2 s) until it returns true.
bool install(std::uintptr_t image_base, std::uint32_t getter_rva, std::uint32_t global_rva);
[[nodiscard]] bool installed() noexcept;
bool uninstall();

RawPad latest() noexcept;

// Drives the controller's motors (0..1) through the game's own GameInput; XInput does not reach them there.
// The game's own rumble goes on: the stronger one wins. Refresh it: it ends after half a second without a call.
// False if it is not possible.
bool set_rumble(float low, float high) noexcept;
// What the game itself asks of the motors, without ours. Known from the first watch_game_rumble() on, and never on PengVIn.
struct Motors { float low{}, high{}; };
[[nodiscard]] Motors game_rumble() noexcept;
void watch_game_rumble() noexcept; // while the player drives; cheap once it works

// Set every frame by the mod. While routing is off, or the game is in a menu, it gets the pad unchanged.
void set_routing(bool active, const trans::PedalContext& context, const Hidden& hidden) noexcept;
// Logs, when it changes, what is pressed and what of it the game gets. For the developer tools, every frame.
void log_buttons() noexcept;
// Buttons the in-game menu uses, also hidden from the game.
void set_captured(std::uint16_t xinput_buttons) noexcept;
// The button that gives the game its own buttons back while it is held, see input/view_layer.hpp.
void set_layer(const input::ViewLayer::Setup& setup) noexcept;
// Replaces the player's pedals while active (the engine test works the throttle itself).
void set_override(bool active, float throttle) noexcept;
// The test driver's controller (src/dev): takes the place of the real one until released, or until the player touches theirs.
[[nodiscard]] bool virtual_supported() noexcept;
void set_virtual(const dev::PadValues& pad) noexcept; // every frame
void release_virtual() noexcept;
[[nodiscard]] bool virtual_touched() noexcept;
// The throttle comes from a key: ease it in and out like a foot, so it can be modulated.
void set_key_throttle(bool held) noexcept;
// The runner turns the keyboard and the mouse wheel into pad buttons (runner_keys.hpp, wheel::echo).
[[nodiscard]] bool keys_become_buttons() noexcept;
// The player drives with the keyboard. Only matters where the game reads it past the pad: see key_pedals.
void set_keyboard(bool active) noexcept;
// True if the pedals are now keys that the game reads itself, so that nothing here could route them.
[[nodiscard]] bool key_pedals() noexcept;
// True when the last routed reading asked for the handbrake (stopped and braking).
[[nodiscard]] bool wants_handbrake() noexcept;
// The pedals as the player presses them, before routing (key throttle eased).
float player_throttle() noexcept;
float player_brake() noexcept;
// The player's brake while it is kept from the game (which would reverse on it), otherwise 0.
float held_brake() noexcept;

} // namespace pad_hook
