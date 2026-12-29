#pragma once

#include <cstdint>

// What the phone is used for, from the two natives that tell of it. Pure logic, unit tested.
namespace input {

enum class PhoneUse {
    Away,
    Screen, // in the hand: every button is the phone's
    Call,   // at the ear: the player drives on, and the mod's buttons stay the mod's
};

class PhoneWatch {
public:
    // `task`: the ped is busy with the phone. `state`: 0 while it dials and 4 while they talk, 9 and 5 with its screen in
    // the hand. It is -1 as soon as the phone is dismissed; the task lasts up to 2 s longer, while it is put away.
    PhoneUse update(bool task, std::int32_t state, std::uint64_t now) noexcept {
        const bool out = task && state >= 0, call = out && (state == 0 || state == 4);
        if (out && !call) last_screen_ = now;
        // The short wait is for the button that dismissed it.
        if (last_screen_ != 0 && now - last_screen_ < kWaitMs) return PhoneUse::Screen;
        return call ? PhoneUse::Call : PhoneUse::Away;
    }

private:
    static constexpr std::uint64_t kWaitMs = 300;
    std::uint64_t last_screen_{};
};

} // namespace input
