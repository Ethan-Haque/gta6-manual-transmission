#pragma once

#include <optional>

// When to put hooks into the game's code, and when to take them out. Pure logic, unit tested.
namespace hooks {

class Switch {
public:
    static constexpr float kOffDelay = 0.5f; // s: the car is given back to the game first, and that takes a few physics steps

    explicit Switch(bool on = false) : on_(on) {}

    // Every tick: the state to change to, nothing while it is right.
    std::optional<bool> update(bool wanted, float dt) {
        unwanted_ = wanted ? 0.0f : unwanted_ + dt;
        if (wanted == on_ || (!wanted && unwanted_ < kOffDelay)) return std::nullopt;
        on_ = wanted;
        return on_;
    }

private:
    bool on_{};
    float unwanted_{};
};

} // namespace hooks
