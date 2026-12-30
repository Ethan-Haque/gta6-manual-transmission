#pragma once

#include "input/dpad_hold.hpp"

#include <cstdint>
#include <string_view>

// What the game itself was told to show in the bottom right corner. Asking it for its actions works for every key they are bound to,
// also where a runner gives it the keyboard past the pad that the mod sees. Pure logic, unit tested.
namespace input {

// The game's name hash (joaat), for names in small letters.
constexpr std::uint32_t action(std::string_view name) {
    std::uint32_t h = 0;
    for (const char c : name) {
        h += static_cast<unsigned char>(c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}

inline constexpr std::uint32_t kPhoneAction = action("input_phone"), kHudAction = action("input_select_radar_mode"),
    kCharacterAction = action("input_show_switch_character"), kRadioAction = action("input_player_menu");
static_assert(kCharacterAction == 0xF72F6DE8);

class CornerSignals {
public:
    struct Reading {
        bool phone{}, hud{}, character{}, radio{}; // the actions above are pressed
        bool wheel_open{};                         // time is slow for a wheel: the radio's, the weapons' or the characters'
        bool operator==(const Reading&) const = default;
    };
    // The D-pad buttons that open the same menus, for DpadHold.
    std::uint16_t update(const Reading& r) noexcept {
        // The radio's and the weapons' wheel both fill the corner. The characters do not need as much room, and the time stays slow a
        // moment longer than their action, so what opened is decided once. A key can open the radio without its action.
        if (!r.wheel_open) wheel_ = Wheel::None;
        else if (wheel_ == Wheel::None) wheel_ = r.character ? Wheel::Characters : Wheel::Large;
        return static_cast<std::uint16_t>((r.phone ? DpadHold::kUp : 0) | (r.hud ? DpadHold::kDown : 0) |
            (r.radio || wheel_ == Wheel::Large ? DpadHold::kLeft : 0) | (r.character ? DpadHold::kRight : 0));
    }

private:
    enum class Wheel : std::uint8_t { None, Large, Characters };
    Wheel wheel_{};
};

} // namespace input
