#pragma once

#include "config.hpp"
#include "trans/gearbox.hpp"

namespace input {

struct Frame {
    trans::DriverInput driver;
    bool toggle_mod{};
    bool toggle_panel{};
    bool controller_connected{};
    bool key_throttle{};   // the throttle comes from a key or button, not a trigger
};

// Polls keyboard and the first connected XInput pad. Presses are edge-triggered: holding a
// key shifts once. Reads nothing while another process's window is in the foreground.
class Poller {
public:
    Frame poll(const Config& config, float dt);

private:
    struct Edge {
        bool previous{};
        bool rising(bool now) { const bool r = now && !previous; previous = now; return r; }
    };
    Edge up_, down_, neutral_, engine_, toggle_mod_, toggle_panel_;
    float keyboard_clutch_{};
};

[[nodiscard]] bool game_has_focus() noexcept;

} // namespace input
