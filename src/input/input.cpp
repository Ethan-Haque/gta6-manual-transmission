#include "input/input.hpp"

#include "core/platform.hpp"
#include "game/pad_hook.hpp"
#include "input/runner_keys.hpp"
#include "input/wheel.hpp"

#include <algorithm>

namespace input {
namespace {

constexpr int kBack = 0x08, kReturn = 0x0D, kLeft = 0x25, kUp = 0x26, kRight = 0x27, kDown = 0x28, kDelete = 0x2E; // VK_*
constexpr int kLeftButton = 0x01, kRightButton = 0x02;

struct PadState {
    bool connected{};
    SystemPad pad{};
    std::uint16_t wheel{}; // of the mouse: the direction flicked, for one frame
};

float trigger(std::uint8_t value, float deadzone) {
    const float v = static_cast<float>(value) / 255.0f;
    return v <= deadzone ? 0.0f : (v - deadzone) / (1.0f - deadzone);
}

// Analog value of a binding list: 1 for a held key or button, the trigger travel for triggers.
float value(const std::vector<keys::Binding>& bindings, const PadState& pad, bool keyboard, float deadzone) {
    float best = 0.0f;
    for (const auto& b : bindings) {
        switch (b.kind) {
        case keys::Kind::Key:
            if (keyboard && key_down(b.code)) best = 1.0f;
            break;
        case keys::Kind::PadButton:
            if (pad.connected && (pad.pad.buttons & b.code)) best = 1.0f;
            break;
        case keys::Kind::PadLeftTrigger:
            if (pad.connected) best = (std::max)(best, trigger(pad.pad.left, deadzone));
            break;
        case keys::Kind::PadRightTrigger:
            if (pad.connected) best = (std::max)(best, trigger(pad.pad.right, deadzone));
            break;
        case keys::Kind::Wheel:
            if (pad.wheel & b.code) best = 1.0f;
            break;
        }
    }
    return best;
}

// True while any digital binding (a key or pad button, not a trigger) is held.
bool digital_held(const std::vector<keys::Binding>& bindings, const PadState& pad, bool keyboard) {
    for (const auto& b : bindings) {
        if (b.kind == keys::Kind::Key && keyboard && key_down(b.code)) return true;
        if (b.kind == keys::Kind::PadButton && pad.connected && (pad.pad.buttons & b.code)) return true;
    }
    return false;
}

} // namespace

Frame Poller::poll(const Config& config, float dt, std::uint16_t captured, bool listening) {
    Frame frame;
    const bool focused = game_has_focus();
    // Prefer the pad as the game reads it (GameInput via the runner: every controller type, and
    // what the player pressed before the mod changes it). Fall back to XInput.
    PadState pad{};
    std::uint16_t layered{};
    if (config.use_controller && focused) {
        const auto raw = pad_hook::latest();
        if (raw.present) {
            pad.connected = true;
            pad.pad.buttons = raw.buttons;
            layered = raw.layered;
            pad.pad.left = static_cast<std::uint8_t>(std::clamp(raw.left_trigger, 0.0f, 1.0f) * 255.0f);
            pad.pad.right = static_cast<std::uint8_t>(std::clamp(raw.right_trigger, 0.0f, 1.0f) * 255.0f);
        } else {
            pad.connected = read_system_pad(pad.pad);
        }
    }
    pad.pad.buttons &= static_cast<std::uint16_t>(~wheel::echo_buttons()); // before anything takes it for the controller
    const auto flicked = wheel::take();
    pad.wheel = focused ? flicked : std::uint16_t{};
    // The keys that the runner turns into buttons, asked for once: each one is a call into the system.
    const bool as_buttons = pad_hook::keys_become_buttons();
    const std::uint32_t runner = focused && as_buttons ? runner_keys::held_keys(key_down) : 0;
    if (focused) {
        frame.menu.open_key = digital_held(config.bindings.open_menu, {}, true);
        frame.menu.up = key_down(kUp);
        frame.menu.down = key_down(kDown);
        frame.menu.left = key_down(kLeft);
        frame.menu.right = key_down(kRight);
        frame.menu.select = key_down(kReturn);
        frame.menu.back = key_down(kBack);
        frame.menu.reset = key_down(kDelete);
        if (pad.connected) frame.menu.pad = pad.pad.buttons;
        frame.menu.layer = keys::pad_buttons(config.bindings.game_buttons);
        // V is View for the runner, and V with Esc must not open the menu.
        if (as_buttons)
            frame.menu.pad &= static_cast<std::uint16_t>(~(frame.menu.layer & runner_keys::buttons(runner)));
        frame.menu.open_combo = keys::pad_buttons(config.bindings.open_menu_pad);
        frame.menu.open_dev_key = digital_held(config.bindings.toggle_panel, pad, true);
        frame.menu.open_dev_combo = keys::pad_buttons(config.bindings.open_dev_pad);
        if (listening)
            for (const auto& b : keys::all())
                if (value({b}, pad, true, config.trigger_deadzone) >= 0.5f) frame.menu.held.push_back(b);
    }
    if (focused) {
        const auto& m = frame.menu;
        bool key = key_down('W') || key_down('A') || key_down('S') || key_down('D') || pad.wheel || m.open_key || m.up || m.down || m.left ||
            m.right || m.select || m.back || m.reset;
        const auto& own = config.bindings;
        for (const auto* list : {&own.shift_up, &own.shift_down, &own.neutral, &own.clutch, &own.engine_start, &own.handbrake, &own.throttle})
            key = key || digital_held(*list, {}, true);
        for (const auto& list : own.gears) key = key || digital_held(list, {}, true);
        // Keys and mouse buttons that the runner turns into pad input do not make it a controller.
        const bool echo = as_buttons && (runner || key_down(kLeftButton) || key_down(kRightButton) || key_down('U') || key_down('O'));
        const bool pad_used = pad.connected && !echo && (pad.pad.buttons || pad.pad.left > 50 || pad.pad.right > 50);
        // A short click of the mouse or a tap of a key is over before its button is.
        const auto now = platform::now_ms();
        if (echo) last_echo_ = now;
        frame.keyboard = device_.update(key, pad_used && now - last_echo_ > 200, now);
    } else {
        frame.keyboard = device_.update(false, false, platform::now_ms());
    }
    pad.pad.buttons &= static_cast<std::uint16_t>(~(captured | layered));
    // What the runner made of the keyboard is not the controller: only the keys themselves count.
    if (focused && as_buttons)
        pad.pad.buttons &= static_cast<std::uint16_t>(~runner_keys::buttons(keys_.update(runner, platform::now_ms())));
    const float dz = config.trigger_deadzone;
    const auto& b = config.bindings;
    auto held = [&](const std::vector<keys::Binding>& list) { return value(list, pad, focused, dz) >= 0.5f; };

    frame.driver.shift_up = up_.rising(held(b.shift_up));
    frame.driver.shift_down = down_.rising(held(b.shift_down));
    frame.driver.neutral = neutral_.rising(held(b.neutral));
    frame.driver.engine_start = engine_.rising(held(b.engine_start));
    for (std::size_t i = 0; i < gears_.size(); ++i)
        if (gears_[i].rising(held(b.gears[i]))) frame.driver.select = i == 0 ? trans::kReverse : static_cast<int>(i);
    frame.toggle_mod = toggle_mod_.rising(held(b.toggle_mod));
    frame.handbrake = held(b.handbrake);
    for (const auto& binding : b.handbrake)
        frame.own_handbrake = frame.own_handbrake || (!games_handbrake(binding) && held({binding}));
    frame.key_throttle = digital_held(b.throttle, pad, focused);
    frame.driver.throttle = value(b.throttle, pad, focused, dz);

    // Clutch: a key or pad button drops it instantly and lets it out over
    // clutch_button_time, from the point where it starts to grip. Triggers are analog.
    const bool key_down = digital_held(b.clutch, pad, focused);
    if (key_down) {
        keyboard_clutch_ = 1.0f;
    } else if (config.clutch_button_time > 0.0f) {
        keyboard_clutch_ = (std::min)(keyboard_clutch_, 1.0f - std::clamp(config.clutch_bite, 0.0f, 0.9f));
        keyboard_clutch_ = (std::max)(0.0f, keyboard_clutch_ - dt / config.clutch_button_time);
    } else {
        keyboard_clutch_ = 0.0f;
    }
    float pad_clutch = 0.0f;
    for (const auto& binding : b.clutch) {
        if (binding.kind == keys::Kind::Key || binding.kind == keys::Kind::PadButton) continue;
        pad_clutch = (std::max)(pad_clutch, value({binding}, pad, focused, dz));
    }
    frame.driver.clutch_pedal = (std::max)(keyboard_clutch_, pad_clutch);
    return frame;
}

} // namespace input
