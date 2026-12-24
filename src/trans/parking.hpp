#pragma once

#include <cmath>

// The car the player has left. Pure logic, unit tested.
//
// In the mod's neutral the game's own gearbox is still in a forward gear, and it gets the car back like that. So the car is
// held once it has almost stopped, until somebody sits in it again.
namespace trans {

// Out of the car the foot is off the clutch: in gear the engine stalls.
inline bool stalls_when_left(int gear, bool stalling, bool auto_clutch) { return gear != 0 && stalling && !auto_clutch; }

class ParkingBrake {
public:
    void leave(bool in_gear) {
        *this = ParkingBrake{};
        watching_ = true;
        slow_ = in_gear ? kSlowInGear : kSlow;
    }
    // Whether the handbrake has to be on.
    bool update(float speed, bool occupied) {
        if (occupied) *this = ParkingBrake{};
        else if (watching_ && std::isfinite(speed) && std::fabs(speed) < slow_) on_ = true; // rolling faster, it rolls out first
        return on_;
    }
    [[nodiscard]] bool watching() const noexcept { return watching_; }

private:
    static constexpr float kSlow = 1.0f, kSlowInGear = 3.0f; // m/s; the dead engine would drag on the car
    float slow_{kSlow};
    bool watching_{}, on_{};
};

} // namespace trans
