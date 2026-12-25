#pragma once

#include <cstdint>
#include <cstdlib>

namespace wheel {

constexpr int kNotch = 120;           // WHEEL_DELTA
constexpr std::uint64_t kQuietMs = 120;

// Turns wheel movement into shifts: one flick is one gear, however many notches it has. Pure, unit tested.
class Flicks {
public:
    // 1: up, -1: down, 0: nothing (yet).
    int add(int delta, std::uint64_t now) {
        if (now - last_ > kQuietMs || (delta > 0) != (sum_ > 0)) {
            sum_ = 0;
            done_ = false;
        }
        last_ = now;
        sum_ += delta;
        if (done_ || std::abs(sum_) < kNotch) return 0;
        done_ = true;
        return sum_ > 0 ? 1 : -1;
    }

private:
    std::uint64_t last_{};
    int sum_{};
    bool done_{};
};

// Directions the mod wants, as bits (the codes of keys::Kind::Wheel).
constexpr std::uint16_t kUp = 1, kDown = 2;

// LMB also makes a short press of D-pad left or right of the wheel, some 40 ms later, whatever the hook below hides.
// The buttons not to believe, for a wheel that last moved at `moved` (0: never). Pure, unit tested.
constexpr std::uint16_t kEchoButtons = 0x0004 | 0x0008; // XINPUT_GAMEPAD_DPAD_LEFT, _RIGHT
constexpr std::uint64_t kEchoMs = 150;
constexpr std::uint16_t echo(std::uint64_t moved, std::uint64_t now) {
    return moved && now < moved + kEchoMs ? kEchoButtons : std::uint16_t{};
}

// The runners read the mouse with GetRawInputData. Hooking that shows the wheel to the mod and keeps it from
// the runner, which would switch weapons. After MinHook is initialized. Off until set_enabled().
bool install();
bool set_enabled(bool on); // with the next hooks::apply()
// False means a call may still be in flight: keep the DLL loaded.
bool uninstall();
// Every frame: the directions to take from the game, 0 for none.
void claim(std::uint16_t directions) noexcept;
// The direction flicked since the last call, 0 for none.
std::uint16_t take() noexcept;
// Pad buttons that may be the wheel right now: after any movement, and after one the mod took from the game.
std::uint16_t echo_buttons() noexcept;
std::uint16_t claimed_echo_buttons() noexcept;

} // namespace wheel
