#pragma once

#include <cstdint>

namespace input {

// Which device the player drives with. The runners mix both into one pad, so while a key is or just was held
// the pad says nothing. Pure, unit tested.
class DeviceInUse {
public:
    // key: a driving or menu key or the wheel; pad: a button or trigger. True: keyboard.
    bool update(bool key, bool pad, std::uint64_t now) {
        if (key) {
            keyboard_ = true;
            last_key_ = now;
        } else if (pad && now - last_key_ > kKeyEchoMs) {
            keyboard_ = false;
        }
        return keyboard_;
    }

private:
    static constexpr std::uint64_t kKeyEchoMs = 500; // the eased key throttle and late button releases
    bool keyboard_{};
    std::uint64_t last_key_{};
};

} // namespace input
