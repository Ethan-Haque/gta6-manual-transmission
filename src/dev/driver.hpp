#pragma once

#include "dev/drive_script.hpp"

#include <cmath>
#include <vector>

// Drives a car through a script: called every tick with what the car does, it says what to do with the controller.
// Pure logic, unit tested; src/dev/session.* connects it to the game.
namespace dev {

struct CarState {
    float x{}, y{};         // m, the game's world: x east, y north
    bool placed{};          // the position is known
    float ahead_x{}, ahead_y{1.0f}; // where the nose points
    float speed{};          // m/s, magnitude
    float rpm{}, wheel_rpm{}, max_rpm{}; // engine, and what the road asks for in the selected gear
    float engagement{};     // clutch, 1 closed
    int gear{};
    int going_in{}; // a gear on its way in while `gear` is neutral, 0 for none
    bool stalled{};
};

struct Controls {
    float gas{}, brake{};
    float steer{};          // -1 left .. 1 right
    float look{};           // -1 down .. 1 up
    bool clutch{}, handbrake{};
    bool up{}, down{}, start{}; // held for a moment, as a finger does
};

// The game ignores the stick near its middle. This is how far to push it for `steer` of the way to full lock.
inline constexpr float kStickDead = 0.21f; // measured with steer-test: 0.20 does nothing, 0.25 turns the car
[[nodiscard]] inline float past_dead_zone(float steer) noexcept {
    return steer == 0.0f ? 0.0f : std::copysign(kStickDead + (1.0f - kStickDead) * std::fabs(steer), steer);
}

// No tyre takes this much speed off in one tick: the car hit something.
[[nodiscard]] inline bool hit_something(float before, float now, float dt) noexcept {
    const float lost = before - now;
    return lost > 1.0f && lost > 40.0f * dt; // m/s, and 4 g
}

class Driver {
public:
    enum class State { Idle, Running, Finished, Failed, Crashed };

    void start(Script script, std::vector<PathPoint> path, const CarState& car);
    void stop() noexcept { state_ = State::Idle; }
    // Call every tick while running. Lets go of everything once it has ended.
    Controls update(float dt, const CarState& car);

    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] bool running() const noexcept { return state_ == State::Running; }
    [[nodiscard]] int step() const noexcept { return step_; }
    [[nodiscard]] const Script& script() const noexcept { return script_; }
    // Where it is or, once it has failed, where it stopped.
    [[nodiscard]] const char* step_name() const noexcept;
    [[nodiscard]] float progress() const noexcept; // along the path, 0..1

private:
    void enter();
    [[nodiscard]] bool met(const Condition& c, const CarState& car) const;
    void work_gas(float dt, const CarState& car);
    void work_gears(float dt, const CarState& car);
    [[nodiscard]] float steer(const CarState& car);

    Script script_;
    std::vector<PathPoint> path_;
    State state_{State::Idle};
    int step_{};
    float time_{};          // in this step
    float speed_{};         // the tick before
    float tap_{};           // seconds a tapped button is still held
    float shift_wait_{};    // before `gear` presses again
    float trim_{};          // integral part of the speed and rev control
    bool fixed_steer_{};
    Gas gas_{Gas::Fixed};
    float gas_value_{};
    bool gas_share_{};
    std::size_t nearest_{}; // point of the path
    float line_x_{}, line_y_{}, line_ahead_x_{}, line_ahead_y_{1.0f}; // the heading to hold
    Controls held_;
};

} // namespace dev
