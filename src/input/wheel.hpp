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

// VODKA reads the mouse with GetRawInputData. Hooking that shows the wheel to the mod and keeps it from
// VODKA, which would switch weapons. After MinHook is initialized.
bool install();
// False means a call may still be in flight: keep the DLL loaded.
bool uninstall();
// Every frame: the directions to take from the game, 0 for none.
void claim(std::uint16_t directions) noexcept;
// The direction flicked since the last call, 0 for none.
std::uint16_t take() noexcept;

} // namespace wheel
