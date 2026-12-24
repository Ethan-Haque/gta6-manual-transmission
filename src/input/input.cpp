#include "input/input.hpp"

#include "game/pad_hook.hpp"
#include "input/runner_keys.hpp"
#include "input/wheel.hpp"

#include <Windows.h>
#include <Xinput.h>

#include <algorithm>

namespace input {
namespace {

struct PadState {
    bool connected{};
    XINPUT_GAMEPAD pad{};
    std::uint16_t wheel{}; // of the mouse: the direction flicked, for one frame
};

PadState read_pad() {
    // XInputGetState on an empty slot is slow, so probe empty slots only every second.
    static DWORD next_probe = 0;
    static int last_slot = -1;
    PadState state;
    const DWORD now = GetTickCount();
    for (DWORD slot = 0; slot < XUSER_MAX_COUNT; ++slot) {
        if (last_slot >= 0 && static_cast<int>(slot) != last_slot) continue;
        if (last_slot < 0 && now < next_probe) break;
        XINPUT_STATE xs{};
        if (XInputGetState(slot, &xs) == ERROR_SUCCESS) {
            last_slot = static_cast<int>(slot);
            state.connected = true;
            state.pad = xs.Gamepad;
            return state;
        }
        if (last_slot >= 0) { last_slot = -1; break; }
    }
    if (last_slot < 0 && now >= next_probe) next_probe = now + 1000;
    return state;
}

float trigger(BYTE value, float deadzone) {
    const float v = static_cast<float>(value) / 255.0f;
    return v <= deadzone ? 0.0f : (v - deadzone) / (1.0f - deadzone);
}

// Analog value of a binding list: 1 for a held key or button, the trigger travel for triggers.
float value(const std::vector<keys::Binding>& bindings, const PadState& pad, bool keyboard, float deadzone) {
    float best = 0.0f;
    for (const auto& b : bindings) {
        switch (b.kind) {
        case keys::Kind::Key:
            if (keyboard && (GetAsyncKeyState(b.code) & 0x8000)) best = 1.0f;
            break;
        case keys::Kind::PadButton:
            if (pad.connected && (pad.pad.wButtons & b.code)) best = 1.0f;
            break;
        case keys::Kind::PadLeftTrigger:
            if (pad.connected) best = (std::max)(best, trigger(pad.pad.bLeftTrigger, deadzone));
            break;
        case keys::Kind::PadRightTrigger:
            if (pad.connected) best = (std::max)(best, trigger(pad.pad.bRightTrigger, deadzone));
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
        if (b.kind == keys::Kind::Key && keyboard && (GetAsyncKeyState(b.code) & 0x8000)) return true;
        if (b.kind == keys::Kind::PadButton && pad.connected && (pad.pad.wButtons & b.code)) return true;
    }
    return false;
}

} // namespace

bool game_has_focus() noexcept {
    DWORD pid{};
    const HWND foreground = GetForegroundWindow();
    return foreground && GetWindowThreadProcessId(foreground, &pid) && pid == GetCurrentProcessId();
}


Frame Poller::poll(const Config& config, float dt, std::uint16_t captured, bool listening) {
    Frame frame;
    const bool focused = game_has_focus();
    // Prefer the pad as the game reads it (GameInput via VODKA: every controller type, and
    // what the player pressed before the mod changes it). Fall back to XInput.
    PadState pad{};
    if (config.use_controller && focused) {
        const auto raw = pad_hook::latest();
        if (raw.present) {
            pad.connected = true;
            pad.pad.wButtons = raw.buttons;
            pad.pad.bLeftTrigger = static_cast<BYTE>(std::clamp(raw.left_trigger, 0.0f, 1.0f) * 255.0f);
            pad.pad.bRightTrigger = static_cast<BYTE>(std::clamp(raw.right_trigger, 0.0f, 1.0f) * 255.0f);
        } else {
            pad = read_pad();
        }
    }
    pad.pad.wButtons &= static_cast<WORD>(~wheel::echo_buttons()); // before anything takes it for the controller
    const auto flicked = wheel::take();
    pad.wheel = focused ? flicked : std::uint16_t{};
    frame.controller_connected = pad.connected;
    if (focused) {
        const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
        frame.menu.open_key = digital_held(config.bindings.open_menu, {}, true);
        frame.menu.up = down(VK_UP);
        frame.menu.down = down(VK_DOWN);
        frame.menu.left = down(VK_LEFT);
        frame.menu.right = down(VK_RIGHT);
        frame.menu.select = down(VK_RETURN);
        frame.menu.back = down(VK_BACK);
        if (pad.connected) frame.menu.pad = pad.pad.wButtons;
        for (const auto& b : config.bindings.open_menu_pad)
            if (b.kind == keys::Kind::PadButton) frame.menu.open_combo |= b.code;
        frame.menu.open_dev_key = digital_held(config.bindings.toggle_panel, pad, true);
        for (const auto& b : config.bindings.open_dev_pad)
            if (b.kind == keys::Kind::PadButton) frame.menu.open_dev_combo |= b.code;
        if (listening)
            for (const auto& b : keys::all())
                if (value({b}, pad, true, config.trigger_deadzone) >= 0.5f) frame.menu.held.push_back(b);
    }
    if (focused) {
        const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
        const auto& m = frame.menu;
        bool key = down('W') || down('A') || down('S') || down('D') || pad.wheel || m.open_key || m.up || m.down || m.left ||
            m.right || m.select || m.back;
        const auto& own = config.bindings;
        for (const auto* list : {&own.shift_up, &own.shift_down, &own.neutral, &own.clutch, &own.engine_start, &own.throttle})
            key = key || digital_held(*list, {}, true);
        for (const auto& list : own.gears) key = key || digital_held(list, {}, true);
        // Keys and mouse buttons that VODKA turns into pad input do not make it a controller.
        const bool echo = runner_keys::held_keys(down) || down(VK_LBUTTON) || down(VK_RBUTTON) || down('U') || down('O');
        const bool pad_used = pad.connected && !echo && (pad.pad.wButtons || pad.pad.bLeftTrigger > 50 || pad.pad.bRightTrigger > 50);
        // A short click of the mouse or a tap of a key is over before its button is.
        const auto now = GetTickCount64();
        if (echo) last_echo_ = now;
        frame.keyboard = device_.update(key, pad_used && now - last_echo_ > 200, now);
    } else {
        frame.keyboard = device_.update(false, false, GetTickCount64());
    }
    pad.pad.wButtons &= static_cast<WORD>(~captured);
    // What VODKA made of the keyboard is not the controller: only the keys themselves count.
    if (focused) {
        const auto keys = runner_keys::held_keys([](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; });
        pad.pad.wButtons &= static_cast<WORD>(~runner_keys::buttons(keys_.update(keys, GetTickCount64())));
    }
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
