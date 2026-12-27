#pragma once

#include <utility>

// Whether the car the player sits in still has to be stolen: hotwired, or opened with a tool. That is the game's business, and starting
// the engine would skip it. Pure logic, unit tested.
namespace trans {

class TheftWatch {
public:
    // The player takes the wheel. `ran_before`: they have had this car's engine running already.
    void enter(bool ran_before) { *this = TheftWatch{}; ran_ = ran_before; }
    void update(bool needs_keys, bool engine_running) {
        // Once it has run it is the player's, whatever the game goes on to say: after a stall they must be able to start it.
        ran_ = ran_ || engine_running;
        const bool before = std::exchange(locked_, needs_keys && !ran_);
        released_ = before && !locked_;
    }
    [[nodiscard]] bool locked() const noexcept { return locked_; }
    [[nodiscard]] bool released() const noexcept { return released_; } // with the last update
    [[nodiscard]] bool ran() const noexcept { return ran_; }

private:
    bool locked_{}, released_{}, ran_{};
};

} // namespace trans
