#pragma once

#include <bitset>
#include <cstdint>

// Most runners make a controller of the keyboard. Others, as Darner with its TrueKeys, give the game the keys themselves.
// Pure logic, unit tested.
namespace input {

using KeySet = std::bitset<256>; // by virtual-key code

// Keys the menu works with: Backspace, Enter, arrows, Delete.
inline constexpr std::uint8_t kMenuKeys[]{0x08, 0x0D, 0x25, 0x26, 0x27, 0x28, 0x2E};
inline constexpr std::uint8_t kWalkKeys[]{'W', 'A', 'S', 'D'};
inline constexpr int kThrottleKey = 'W', kBrakeKey = 'S'; // where the game reads the keyboard itself

// Finds out which of the two it is, from what the pad reads while the player holds W at the wheel.
class KeyRoute {
public:
    struct Reading {
        bool throttle_key{};  // held, at the wheel, in the game's window
        float throttle{};     // the pad's right trigger
        bool pad_at_rest{};   // no button, trigger or stick. W may be the stick: LMB without its keyboard driving
    };
    // True: the keys do not come through the pad.
    bool update(const Reading& r, std::uint64_t now) {
        if (!r.throttle_key || !r.pad_at_rest) since_ = 0;
        if (!r.throttle_key) return direct_;
        if (r.throttle > kPressed) direct_ = false;
        else if (r.pad_at_rest && !since_) since_ = now;
        else if (r.pad_at_rest && now - since_ >= kSureMs) direct_ = true;
        return direct_;
    }

private:
    static constexpr float kPressed = 0.05f;
    static constexpr std::uint64_t kSureMs = 300; // a runner may press the trigger slowly
    std::uint64_t since_{};
    bool direct_{};
};

// Which keys to keep from the game. Whose a press is does not change until the key is let go. Only those for walking go back to the
// game as soon as the mod does not claim them any more: the player may hold one while getting out.
class KeyFilter {
public:
    KeySet update(const KeySet& down, const KeySet& claimed) {
        const KeySet pressed = down & ~down_;
        for (const auto key : kWalkKeys) if (!claimed[key]) hidden_.reset(key);
        hidden_ = down & (hidden_ | (pressed & claimed));
        down_ = down;
        return hidden_;
    }

private:
    KeySet down_, hidden_;
};

} // namespace input
