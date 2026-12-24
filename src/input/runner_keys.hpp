#pragma once

#include "input/keys.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

// The runners turn the keyboard into a virtual controller, so many keys also arrive as pad buttons. This tells
// those apart from a real controller. Pure logic, unit tested.
namespace runner_keys {

struct Key {
    std::uint16_t code;    // virtual-key code
    std::uint16_t buttons; // XINPUT_GAMEPAD_* masks it can become
};

// The default keys of all runners together: VODKA's bindings.ini, and where others differ.
inline constexpr std::array kKeys{
    Key{0xA0, 0x1000}, Key{0xA1, 0x1000}, Key{0x0D, 0x1000}, // Shift, Enter: A
    Key{0x20, 0x1000 | 0x4000},                              // Space: A (handbrake) in a car, X elsewhere
    Key{'R', 0x2000}, Key{0x08, 0x2000},                     // R, Backspace: B
    Key{'X', 0x4000}, Key{'F', 0x8000},                      // X, Y
    Key{0x09, 0x0100},                                       // Tab: LB
    Key{'Q', 0x0200}, Key{0x06, 0x0200},                     // Q, Mouse5: RB
    Key{0xA2, 0x0040}, Key{0xA3, 0x0040},                    // Ctrl: LS
    Key{'C', 0x0080}, Key{0x04, 0x0080},                     // C, Mouse3: RS
    Key{0x14, 0x00C0}, Key{0x05, 0x00C0},                    // Caps Lock, Mouse4: LS + RS
    Key{0x1B, 0x0010}, Key{'V', 0x0020},                     // Esc: Menu, V: View
    Key{0x26, 0x0001}, Key{0x28, 0x0002}, Key{0x25, 0x0004}, Key{0x27, 0x0008}, // arrows: D-pad
    Key{'E', 0x0008 | 0x0200},                               // E: D-pad right, in LARP RB
};
static_assert(kKeys.size() <= 32);

// Sets of keys are bits: bit i is kKeys[i].
template<typename Held>
std::uint32_t held_keys(Held&& held) {
    std::uint32_t bits{};
    for (std::size_t i = 0; i < kKeys.size(); ++i) if (held(kKeys[i].code)) bits |= 1u << i;
    return bits;
}

inline std::uint32_t bound_keys(const std::vector<keys::Binding>& bindings) {
    return held_keys([&](std::uint16_t code) {
        for (const auto& b : bindings) if (b.kind == keys::Kind::Key && b.code == code) return true;
        return false;
    });
}

// VODKA lets go of the button a little after the key. This keeps a key held for that long.
class Linger {
public:
    std::uint32_t update(std::uint32_t held, std::uint64_t now) {
        std::uint32_t out = held;
        for (std::size_t i = 0; i < kKeys.size(); ++i) {
            if (held & (1u << i)) until_[i].store(now + kLingerMs, std::memory_order_relaxed);
            else if (now < until_[i].load(std::memory_order_relaxed)) out |= 1u << i;
        }
        return out;
    }

private:
    static constexpr std::uint64_t kLingerMs = 150;
    std::array<std::atomic<std::uint64_t>, kKeys.size()> until_{};
};

// The pad buttons these keys can become.
constexpr std::uint16_t buttons(std::uint32_t keys) {
    std::uint16_t out{};
    for (std::size_t i = 0; i < kKeys.size(); ++i) if (keys & (1u << i)) out |= kKeys[i].buttons;
    return out;
}

// What to keep from the game: the mod's own buttons, and those made by the mod's own keys. A key the mod
// does not use still works in the game, also when it becomes the same button.
constexpr std::uint16_t hidden(std::uint16_t own_buttons, std::uint32_t own_keys, std::uint32_t held) {
    return static_cast<std::uint16_t>((own_buttons | buttons(held & own_keys)) & ~buttons(held & ~own_keys));
}

} // namespace runner_keys
