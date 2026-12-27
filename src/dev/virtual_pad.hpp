#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>

// The test driver's controller, put in the place of the real one where the game reads it. The tick sets it, the thread
// that reads the pad uses it. Pure, unit tested.
namespace dev {

struct PadValues {
    std::uint32_t buttons{}; // GameInputGamepadButtons
    float left{}, right{};   // triggers
    float stick{};           // left one, sideways
    float look{};            // right one, up and down; 0 leaves the real one alone
};

class VirtualPad {
public:
    static constexpr std::uint64_t kStaleMs = 250;

    void set(const PadValues& pad, std::uint64_t now) noexcept {
        buttons_.store(pad.buttons, std::memory_order_relaxed);
        left_.store(pad.left, std::memory_order_relaxed);
        right_.store(pad.right, std::memory_order_relaxed);
        stick_.store(pad.stick, std::memory_order_relaxed);
        look_.store(pad.look, std::memory_order_relaxed);
        set_at_.store(now, std::memory_order_relaxed);
        if (!active_.exchange(true, std::memory_order_acq_rel)) touched_.store(false, std::memory_order_relaxed);
    }
    void release() noexcept { active_.store(false, std::memory_order_release); }
    [[nodiscard]] bool active() const noexcept { return active_.load(std::memory_order_acquire); }
    // The player has used the real controller since it began.
    [[nodiscard]] bool touched() const noexcept { return touched_.load(std::memory_order_relaxed); }

    // True: `pad`, the real one, was replaced. A touch gives the real one back in the same reading.
    bool apply(PadValues& pad, std::uint64_t now) noexcept {
        if (!active()) return false;
        if (pad.buttons || pad.left > 0.2f || pad.right > 0.2f || std::fabs(pad.stick) > 0.4f)
            touched_.store(true, std::memory_order_relaxed);
        if (touched()) return false;
        const auto at = set_at_.load(std::memory_order_relaxed);
        if (now > at && now - at > kStaleMs) pad = {}; // the tick stands still: let go
        else pad = {buttons_.load(std::memory_order_relaxed), left_.load(std::memory_order_relaxed),
            right_.load(std::memory_order_relaxed), stick_.load(std::memory_order_relaxed),
            look_.load(std::memory_order_relaxed)};
        return true;
    }

private:
    std::atomic<bool> active_{}, touched_{};
    std::atomic<std::uint32_t> buttons_{};
    std::atomic<float> left_{}, right_{}, stick_{}, look_{};
    std::atomic<std::uint64_t> set_at_{};
};

} // namespace dev
