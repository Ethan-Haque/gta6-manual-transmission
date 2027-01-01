#pragma once

#include "config.hpp"
#include "input/device.hpp"
#include "input/key_route.hpp"
#include "input/runner_keys.hpp"
#include "menu/menu.hpp"
#include "trans/gearbox.hpp"

#include <array>
#include <tuple>

namespace input {

// The game's own handbrake buttons, Space and A. With any other the mod pulls it alone.
[[nodiscard]] inline bool games_handbrake(const keys::Binding& b) noexcept {
    return (b.kind == keys::Kind::Key && b.code == 0x20) || (b.kind == keys::Kind::PadButton && b.code == 0x1000);
}

struct Frame {
    trans::DriverInput driver;
    bool toggle_mod{};
    bool handbrake{};      // its button is held
    bool own_handbrake{};  // one that is not the game's too
    menu::Input menu;
    bool keyboard{};       // the player uses the keyboard, not the controller
    bool key_throttle{};   // the throttle comes from a key or button, not a trigger
};

// Polls keyboard and the first connected XInput pad. Presses are edge-triggered: holding a
// key shifts once. Reads nothing while another process's window is in the foreground.
class Poller {
public:
    // Pad buttons in `captured` belong to the menu and do not reach the gearbox. `listening`: the menu
    // waits for a new binding, and wants to know everything that is held.
    Frame poll(const Config& config, float dt, std::uint16_t captured, bool listening);

private:
    struct Edge {
        bool previous{};
        bool rising(bool now) { const bool r = now && !previous; previous = now; return r; }
    };
    Edge up_, down_, neutral_, engine_, toggle_mod_;
    std::array<Edge, std::tuple_size_v<decltype(Bindings::gears)>> gears_;
    float keyboard_clutch_{};
    runner_keys::Linger keys_;
    DeviceInUse device_;
    std::uint64_t last_echo_{};
};

// --- what the system tells, in src/platform/<system>/input.cpp ---

[[nodiscard]] bool game_has_focus() noexcept;
[[nodiscard]] bool key_down(int virtual_key) noexcept; // a key or mouse button

// Buttons as XINPUT_GAMEPAD_* masks, triggers 0..255.
struct SystemPad {
    std::uint16_t buttons{};
    std::uint8_t left{}, right{};
};
// A controller that is not read through the game. False if there is none.
bool read_system_pad(SystemPad& pad);
// The pedals as keys, where the game reads the keyboard itself. Without the focus both count as let go.
struct KeyPedals { float throttle{}, brake{}; };
[[nodiscard]] inline KeyPedals held_pedals() noexcept {
    if (!game_has_focus()) return {};
    return {key_down(kThrottleKey) ? 1.0f : 0.0f, key_down(kBrakeKey) ? 1.0f : 0.0f};
}
// A PlayStation controller is connected. Cheap enough for every frame.
[[nodiscard]] bool playstation_pad() noexcept;

} // namespace input
