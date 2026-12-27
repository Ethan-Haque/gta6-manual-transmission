#pragma once

#include "trans/pedals.hpp"

#include <atomic>
#include <cstdint>

#include "input/key_route.hpp"
#include "input/runner_keys.hpp"
#include "input/view_layer.hpp"

// What the game gets of a controller while the mod works: the pedals go through the manual gearbox, the mod's own
// buttons are left out. The tick sets it up; the thread that reads the pad uses it. Knows nothing of where the pad
// comes from, unit tested.
namespace input {

struct Pad {
    std::uint32_t buttons{}; // GameInputGamepadButtons
    float left{}, right{};   // triggers
};

std::uint16_t to_xinput(std::uint32_t gameinput_buttons) noexcept;
std::uint32_t to_gameinput(std::uint16_t xinput_buttons) noexcept;

// What to keep from the game while driving.
struct Hidden {
    std::uint16_t buttons{};  // XINPUT_GAMEPAD_* masks bound in the mod
    std::uint32_t keys{};     // keys bound in the mod, as runner_keys bits
    std::uint16_t blocked{};  // never let through, whatever makes them
    bool left_trigger{}, right_trigger{};
    KeySet own_keys; // the same keys by virtual-key code, where the game reads the keyboard itself
};

class PadRouter {
public:
    enum class Result { Paused, Unrouted, Routed };
    struct Moment {
        std::uint64_t now{};
        bool paused{};                     // every button and pedal is the game's
        std::uint32_t (*held_keys)(){};    // runner_keys that are down; null: keys never become buttons
        std::uint16_t (*echo_buttons)(){}; // made by the mouse wheel; may be null
    };

    // --- the reading thread ---
    // Changes `pad` to what the game gets.
    Result apply(Pad& pad, const Moment& moment) noexcept;
    // Only the buttons: the pedals come from elsewhere.
    Result apply_buttons(Pad& pad, const Moment& moment) noexcept;
    // The pedals as the player presses them, through the gearbox.
    trans::Pedals route(trans::Pedals player, std::uint64_t now) noexcept;

    // --- the tick ---
    void set_routing(bool active, const trans::PedalContext& context, const Hidden& hidden) noexcept;
    void set_captured(std::uint16_t xinput_buttons) noexcept;
    void set_layer(const ViewLayer::Setup& setup) noexcept;
    void set_override(bool active, float throttle) noexcept;
    void set_key_throttle(bool held) noexcept { key_throttle_.store(held, std::memory_order_relaxed); }

    // Buttons pressed while the layer was held: not for driving.
    [[nodiscard]] std::uint16_t layered() const noexcept { return layer_.layered(); }
    // The button that works the layer now, 0 while it is off.
    [[nodiscard]] std::uint16_t layer_button() const noexcept {
        return layer_active_.load(std::memory_order_acquire) ? layer_button_.load(std::memory_order_relaxed) : std::uint16_t{};
    }
    // What the game got at the last reading, XINPUT_GAMEPAD_* masks.
    [[nodiscard]] std::uint16_t passed() const noexcept { return passed_.load(std::memory_order_relaxed); }
    [[nodiscard]] bool routing() const noexcept { return routing_.load(std::memory_order_acquire); }
    [[nodiscard]] float player_throttle() const noexcept { return player_throttle_.load(std::memory_order_relaxed); }
    [[nodiscard]] float player_brake() const noexcept { return player_brake_.load(std::memory_order_relaxed); }
    [[nodiscard]] float held_brake() const noexcept { return held_brake_.load(std::memory_order_relaxed); }
    [[nodiscard]] bool wants_handbrake() const noexcept { return handbrake_.load(std::memory_order_relaxed); }

private:
    float ease_throttle(float pressed, std::uint64_t now) noexcept;
    std::uint16_t apply_layer(Pad& pad, const Moment& moment) noexcept;
    Result filter_buttons(Pad& pad, const Moment& moment) noexcept;
    void hide_buttons(Pad& pad, const Moment& moment, std::uint16_t owned) noexcept;

    std::atomic<bool> routing_{};
    std::atomic<int> gear_{};
    std::atomic<float> engagement_{1.0f}, speed_{}, forward_{};
    std::atomic<bool> stalled_{}, burnout_{}, free_engine_{}, free_revs_{}, at_rest_{}, free_roll_{};
    std::atomic<std::uint16_t> hidden_{}, blocked_{}, passed_{}; // XInput masks
    std::atomic<std::uint32_t> own_keys_{};
    runner_keys::Linger keys_;
    ViewLayer layer_;
    std::atomic<bool> layer_active_{};
    std::atomic<std::uint16_t> layer_button_{}, layer_chords_{};
    std::atomic<std::uint32_t> captured_{};
    std::atomic<bool> hide_left_{}, hide_right_{};
    std::atomic<bool> handbrake_{};
    std::atomic<float> held_brake_{}, player_throttle_{}, player_brake_{};
    std::atomic<bool> override_{};
    std::atomic<float> override_throttle_{};
    std::atomic<bool> key_throttle_{}, easing_{};
    std::atomic<float> eased_{};
    std::atomic<std::uint64_t> eased_at_{};
};

} // namespace input
