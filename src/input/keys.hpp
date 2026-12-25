#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Names used in mt.ini for keys and controller buttons, e.g. "LSHIFT", "F9", "PAD_B", "PAD_LT".
namespace keys {

enum class Kind : std::uint8_t { Key, PadButton, PadLeftTrigger, PadRightTrigger, Wheel };

struct Binding {
    Kind kind{Kind::Key};
    std::uint16_t code{}; // virtual-key code, or XINPUT_GAMEPAD_* button mask, or 1 and 2 for the wheel up and down

    bool operator==(const Binding&) const = default;
};

enum class Device : std::uint8_t { Keyboard, Mouse, Pad };
Device device(const Binding& binding);

std::optional<Binding> parse_one(std::string_view name);
// Comma-separated; unknown names are reported through `unknown` and skipped.
std::vector<Binding> parse_list(std::string_view text, std::vector<std::string>* unknown = nullptr);
// Every key and button that has a name.
const std::vector<Binding>& all();
// The pad buttons in it, as XINPUT_GAMEPAD_* masks.
std::uint16_t pad_buttons(const std::vector<Binding>& bindings);
std::string format_list(const std::vector<Binding>& bindings);
// The names of a PlayStation controller's buttons from here on, or an Xbox one's. Only what the player reads changes,
// mt.ini keeps PAD_A and so on. Any thread may ask.
void use_playstation_names(bool on) noexcept;
bool playstation_names() noexcept;
// As the player reads it: "Left Shift", "D-pad right", "Circle".
std::string display_name(const Binding& binding);
std::string display_list(const std::vector<Binding>& bindings, std::string_view separator);
// "E or Wheel up": what the keyboard and mouse, or the controller, have for an action. If they have nothing, what the
// other one has.
std::string display_for(const std::vector<Binding>& bindings, bool keyboard);

// For hud/glyphs.hpp: "[E] or [WHEEL_UP]", all of them or what display_for() names. Empty for none.
std::string glyph_list(const std::vector<Binding>& bindings, std::string_view separator);
std::string glyphs_for(const std::vector<Binding>& bindings, bool keyboard, std::string_view separator);

} // namespace keys
