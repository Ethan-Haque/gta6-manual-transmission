#include "input/keys.hpp"

#include "core/ini.hpp"

#include <array>
#include <atomic>
#include <utility>

namespace keys {
namespace {

struct Named {
    const char* name;
    Binding binding;
};

// XINPUT_GAMEPAD_* masks, repeated here so this file needs no Windows headers.
constexpr std::array kNames{
    Named{"SPACE", {Kind::Key, 0x20}}, Named{"ENTER", {Kind::Key, 0x0D}},
    Named{"TAB", {Kind::Key, 0x09}}, Named{"BACKSPACE", {Kind::Key, 0x08}},
    Named{"LSHIFT", {Kind::Key, 0xA0}}, Named{"RSHIFT", {Kind::Key, 0xA1}},
    Named{"LCTRL", {Kind::Key, 0xA2}}, Named{"RCTRL", {Kind::Key, 0xA3}},
    Named{"LALT", {Kind::Key, 0xA4}}, Named{"RALT", {Kind::Key, 0xA5}},
    Named{"UP", {Kind::Key, 0x26}}, Named{"DOWN", {Kind::Key, 0x28}},
    Named{"LEFT", {Kind::Key, 0x25}}, Named{"RIGHT", {Kind::Key, 0x27}},
    Named{"INSERT", {Kind::Key, 0x2D}}, Named{"DELETE", {Kind::Key, 0x2E}},
    Named{"HOME", {Kind::Key, 0x24}}, Named{"END", {Kind::Key, 0x23}},
    Named{"PAGEUP", {Kind::Key, 0x21}}, Named{"PAGEDOWN", {Kind::Key, 0x22}},
    Named{"NUMPAD0", {Kind::Key, 0x60}}, Named{"NUMPAD1", {Kind::Key, 0x61}},
    Named{"NUMPAD2", {Kind::Key, 0x62}}, Named{"NUMPAD3", {Kind::Key, 0x63}},
    Named{"NUMPAD4", {Kind::Key, 0x64}}, Named{"NUMPAD5", {Kind::Key, 0x65}},
    Named{"NUMPAD6", {Kind::Key, 0x66}}, Named{"NUMPAD7", {Kind::Key, 0x67}},
    Named{"NUMPAD8", {Kind::Key, 0x68}}, Named{"NUMPAD9", {Kind::Key, 0x69}},
    Named{"MOUSE3", {Kind::Key, 0x04}}, Named{"MOUSE4", {Kind::Key, 0x05}}, Named{"MOUSE5", {Kind::Key, 0x06}},
    Named{"WHEEL_UP", {Kind::Wheel, 1}}, Named{"WHEEL_DOWN", {Kind::Wheel, 2}},
    Named{"PAD_UP", {Kind::PadButton, 0x0001}}, Named{"PAD_DOWN", {Kind::PadButton, 0x0002}},
    Named{"PAD_LEFT", {Kind::PadButton, 0x0004}}, Named{"PAD_RIGHT", {Kind::PadButton, 0x0008}},
    Named{"PAD_START", {Kind::PadButton, 0x0010}}, Named{"PAD_BACK", {Kind::PadButton, 0x0020}},
    Named{"PAD_LS", {Kind::PadButton, 0x0040}}, Named{"PAD_RS", {Kind::PadButton, 0x0080}},
    Named{"PAD_LB", {Kind::PadButton, 0x0100}}, Named{"PAD_RB", {Kind::PadButton, 0x0200}},
    Named{"PAD_A", {Kind::PadButton, 0x1000}}, Named{"PAD_B", {Kind::PadButton, 0x2000}},
    Named{"PAD_X", {Kind::PadButton, 0x4000}}, Named{"PAD_Y", {Kind::PadButton, 0x8000}},
    Named{"PAD_LT", {Kind::PadLeftTrigger, 0}}, Named{"PAD_RT", {Kind::PadRightTrigger, 0}},
};

std::string upper(std::string_view text) {
    std::string out(text);
    for (auto& c : out) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return out;
}

} // namespace

Device device(const Binding& binding) {
    if (binding.kind == Kind::Wheel || (binding.kind == Kind::Key && binding.code <= 0x06)) return Device::Mouse;
    return binding.kind == Kind::Key ? Device::Keyboard : Device::Pad;
}

std::optional<Binding> parse_one(std::string_view name) {
    const auto n = upper(ini::trim(name));
    if (n.size() == 1 && ((n[0] >= 'A' && n[0] <= 'Z') || (n[0] >= '0' && n[0] <= '9')))
        return Binding{Kind::Key, static_cast<std::uint16_t>(n[0])};
    if (n.size() >= 2 && n.size() <= 3 && n[0] == 'F') {
        const auto number = ini::parse_integer(std::string_view(n).substr(1));
        if (number && *number >= 1 && *number <= 24)
            return Binding{Kind::Key, static_cast<std::uint16_t>(0x70 + *number - 1)};
    }
    for (const auto& named : kNames) if (n == named.name) return named.binding;
    return std::nullopt;
}

std::vector<Binding> parse_list(std::string_view text, std::vector<std::string>* unknown) {
    std::vector<Binding> result;
    while (!text.empty()) {
        const auto comma = text.find(',');
        const auto item = ini::trim(text.substr(0, comma));
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        if (item.empty()) continue;
        if (const auto binding = parse_one(item)) {
            result.push_back(*binding);
        } else if (unknown) {
            unknown->emplace_back(item);
        }
    }
    return result;
}

const std::vector<Binding>& all() {
    static const std::vector<Binding> list = [] {
        std::vector<Binding> out;
        for (const auto& named : kNames) out.push_back(named.binding);
        for (std::uint16_t c = 'A'; c <= 'Z'; ++c) out.push_back({Kind::Key, c});
        for (std::uint16_t c = '0'; c <= '9'; ++c) out.push_back({Kind::Key, c});
        for (std::uint16_t f = 0x70; f <= 0x87; ++f) out.push_back({Kind::Key, f}); // F1-F24
        return out;
    }();
    return list;
}

std::uint16_t pad_buttons(const std::vector<Binding>& bindings) {
    std::uint16_t mask{};
    for (const auto& b : bindings) if (b.kind == Kind::PadButton) mask |= b.code;
    return mask;
}

std::string format_list(const std::vector<Binding>& bindings) {
    std::string out;
    for (const auto& binding : bindings) {
        std::string name;
        for (const auto& named : kNames) {
            if (named.binding == binding) { name = named.name; break; }
        }
        if (name.empty() && binding.kind == Kind::Key) {
            const auto c = binding.code;
            if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) name = std::string(1, static_cast<char>(c));
            else if (c >= 0x70 && c <= 0x87) name = "F" + std::to_string(c - 0x70 + 1);
        }
        if (name.empty()) continue;
        if (!out.empty()) out += ", ";
        out += name;
    }
    return out;
}

namespace { std::atomic<bool> g_playstation{}; }

void use_playstation_names(bool on) noexcept { g_playstation.store(on, std::memory_order_relaxed); }
bool playstation_names() noexcept { return g_playstation.load(std::memory_order_relaxed); }

std::string display_name(const Binding& binding) {
    static const std::pair<const char*, const char*> playstation[]{
        {"PAD_A", "Cross"}, {"PAD_B", "Circle"}, {"PAD_X", "Square"}, {"PAD_Y", "Triangle"}, {"PAD_LB", "L1"}, {"PAD_RB", "R1"},
        {"PAD_LT", "L2"}, {"PAD_RT", "R2"}, {"PAD_LS", "L3"}, {"PAD_RS", "R3"}, {"PAD_START", "Options"}, {"PAD_BACK", "Create"}};
    static const std::pair<const char*, const char*> names[]{
        {"PAD_UP", "D-pad up"}, {"PAD_DOWN", "D-pad down"}, {"PAD_LEFT", "D-pad left"}, {"PAD_RIGHT", "D-pad right"},
        {"PAD_START", "Menu"}, {"PAD_BACK", "View"}, {"LSHIFT", "Left Shift"}, {"RSHIFT", "Right Shift"},
        {"MOUSE3", "Middle mouse"}, {"MOUSE4", "Mouse 4"}, {"MOUSE5", "Mouse 5"}, {"WHEEL_UP", "Wheel up"}, {"WHEEL_DOWN", "Wheel down"},
        {"LCTRL", "Left Ctrl"}, {"RCTRL", "Right Ctrl"}, {"LALT", "Left Alt"}, {"RALT", "Right Alt"},
        {"ENTER", "Enter"}, {"BACKSPACE", "Backspace"}, {"SPACE", "Space"}, {"TAB", "Tab"}, {"DELETE", "Delete"}};
    const auto text = format_list({binding});
    if (playstation_names())
        for (const auto& [from, to] : playstation) if (text == from) return to;
    for (const auto& [from, to] : names) if (text == from) return to;
    return text.rfind("PAD_", 0) == 0 ? text.substr(4) : text;
}

std::string display_list(const std::vector<Binding>& bindings, std::string_view separator) {
    std::string out;
    for (const auto& b : bindings) {
        if (!out.empty()) out += separator;
        out += display_name(b);
    }
    return out;
}

namespace {
std::vector<Binding> of_device(const std::vector<Binding>& bindings, bool keyboard) {
    std::vector<Binding> own;
    for (const auto& b : bindings) if ((device(b) != Device::Pad) == keyboard) own.push_back(b);
    return own.empty() ? bindings : own;
}
} // namespace

std::string display_for(const std::vector<Binding>& bindings, bool keyboard) {
    const auto text = display_list(of_device(bindings, keyboard), " or ");
    return text.empty() ? "(not set)" : text;
}

std::string glyph_list(const std::vector<Binding>& bindings, std::string_view separator) {
    std::string out;
    for (const auto& b : bindings) {
        if (!out.empty()) out += separator;
        out += "[" + format_list({b}) + "]";
    }
    return out;
}

std::string glyphs_for(const std::vector<Binding>& bindings, bool keyboard, std::string_view separator) {
    return glyph_list(of_device(bindings, keyboard), separator);
}

} // namespace keys
