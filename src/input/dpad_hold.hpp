#pragma once

#include <cstdint>

// Which of the D-pad's menus the game shows. Pure logic, unit tested.
namespace input {

// A tap left or right works the indicators, and only holding the button opens the menu. Up and down open theirs at once.
class DpadHold {
public:
    static constexpr float kHold = 0.2f; // seconds

    // `buttons`: what the game gets, as XINPUT_GAMEPAD_* masks. Returns those whose menu is open.
    std::uint16_t update(std::uint16_t buttons, float dt) noexcept {
        const auto held = [&](std::uint16_t button, float& time) {
            if (!(buttons & button)) time = -1.0f;
            else time = time < 0.0f ? 0.0f : time + dt; // the first time it is seen it has just been pressed
            return time >= kHold ? button : std::uint16_t{};
        };
        const auto left = held(kLeft, left_), right = held(kRight, right_);
        return open_ = static_cast<std::uint16_t>((buttons & (kUp | kDown)) | left | right);
    }
    [[nodiscard]] std::uint16_t open() const noexcept { return open_; }

    static constexpr std::uint16_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008;

private:
    float left_{-1.0f}, right_{-1.0f}; // seconds held, negative when not
    std::uint16_t open_{};
};

} // namespace input
