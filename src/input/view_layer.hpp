#pragma once

#include <atomic>
#include <cstdint>

// Holding one button (View) gives the player the game's own buttons while the mod uses them for driving. It is also
// what the menu's combos start with. Everything is settled at the reading that brings a press: a press that is hidden a
// frame later has already opened the phone. Knows nothing of where the pad comes from, unit tested.
namespace input {

class ViewLayer {
public:
    static constexpr std::uint64_t kTapMs = 400;   // let go sooner, it was meant for the game
    static constexpr std::uint64_t kPulseMs = 100; // and this long the game then sees it

    struct Setup {
        bool active{};
        std::uint16_t button{}; // XINPUT_GAMEPAD_* masks; no button: no layer
        std::uint16_t chords{}; // do something in the mod together with the button, so the game never gets them
    };
    struct Out {
        std::uint16_t buttons{}; // what is left for the game
        std::uint16_t owned{};   // pressed under the layer: the game's, whatever they are bound to in the mod
    };

    // `raw`: what is pressed. `by_keys`: what of it a keyboard may have made.
    Out update(std::uint16_t raw, std::uint16_t by_keys, const Setup& setup, std::uint64_t now) noexcept {
        const auto pressed = static_cast<std::uint16_t>(raw & ~last_.exchange(raw, relaxed));
        bool held = held_.load(relaxed);
        if (setup.active && (pressed & setup.button & ~by_keys)) {
            held = true;
            button_.store(setup.button, relaxed);
            used_.store(false, relaxed);
            since_.store(now, relaxed);
            pulse_until_.store(0, relaxed);
        }
        const auto button = button_.load(relaxed);
        if (held && !(raw & button)) {
            held = false;
            if (setup.active && !used_.load(relaxed) && now - since_.load(relaxed) < kTapMs) pulse_until_.store(now + kPulseMs, relaxed);
        }
        held_.store(held, relaxed);

        // Whose a button is does not change until it is let go, also when View is let go first.
        auto under = static_cast<std::uint16_t>(under_.load(relaxed) & raw);
        auto secret = static_cast<std::uint16_t>(secret_.load(relaxed) & raw);
        const auto fresh = static_cast<std::uint16_t>(pressed & ~button);
        if (held && setup.active && fresh) {
            under |= fresh;
            secret |= static_cast<std::uint16_t>(fresh & setup.chords);
            used_.store(true, relaxed);
        }
        under_.store(under, relaxed);
        secret_.store(secret, relaxed);

        Out out{static_cast<std::uint16_t>(raw & ~secret), static_cast<std::uint16_t>(under & ~secret)};
        if (held) out.buttons &= static_cast<std::uint16_t>(~button);
        else if (now < pulse_until_.load(relaxed)) out.buttons |= button;
        return out;
    }

    // Everything pressed under the layer and not let go yet: not for driving.
    [[nodiscard]] std::uint16_t layered() const noexcept { return under_.load(relaxed); }

private:
    static constexpr auto relaxed = std::memory_order_relaxed;
    std::atomic<std::uint16_t> last_{}, button_{}, under_{}, secret_{};
    std::atomic<bool> held_{}, used_{};
    std::atomic<std::uint64_t> since_{}, pulse_until_{};
};

} // namespace input
