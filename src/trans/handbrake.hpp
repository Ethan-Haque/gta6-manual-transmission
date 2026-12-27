#pragma once

#include "trans/drive_input.hpp"
#include "trans/pedals.hpp"

#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

// The handbrake as something the car has: it stays as it was set, also while the player is out of the car. Holding the
// game's handbrake button is not part of it. Pure logic, unit tested.
namespace trans {

struct HandbrakeInput {
    bool button{};      // the handbrake button is held
    bool gear{};        // one is selected
    bool engine_on{};
    float speed{};      // m/s, magnitude
    float engagement{}; // of the clutch, 0 open .. 1 closed
    float bite{};       // where it starts to grip
    float throttle{};
    float brake{};
};

class Handbrake {
public:
    enum class State { Unknown, Off, On };
    enum class Change { None, Set, Released, PulledAway, FoundOn, FoundOff };

    // The player gets in. Without a value nobody knows how the car was left.
    void enter(std::optional<bool> remembered) {
        *this = Handbrake{};
        if (remembered) state_ = *remembered ? State::On : State::Off;
    }
    // Of a car nobody knows: found with its engine off it was parked, taken from someone it was not. That it was `taken`
    // can show a moment later, and the engine may stand during the theft.
    Change find(float rpm, float idle_rpm, bool taken) {
        if (taken && (state_ == State::Unknown || guessed_)) {
            release();
            return Change::FoundOff;
        }
        if (state_ != State::Unknown || !(idle_rpm > 0.0f)) return Change::None;
        const bool parked = rpm < kEngineStands * idle_rpm;
        state_ = parked ? State::On : State::Off;
        guessed_ = parked;
        return parked ? Change::FoundOn : Change::FoundOff;
    }
    Change update(const HandbrakeInput& in, float dt) {
        const float speed = std::fabs(in.speed);
        const bool stands = speed < kStandstillSpeed; // false for NaN
        const bool pressed = in.button && !button_, let_go = !in.button && button_;
        button_ = in.button;
        if (pressed) {
            held_ = 0.0f;
            // Moving, or with gas, it is the game's: a slide or a burnout.
            tap_ = state_ == State::On || (stands && in.throttle < kPedalReleased);
        } else if (in.button) {
            held_ += dt;
        }
        if (state_ == State::Unknown && speed >= kStandstillSpeed) {
            state_ = State::Off;
            return Change::FoundOff;
        }
        if (state_ == State::On && in.gear && in.engine_on && in.engagement > in.bite && in.throttle >= kPedalReleased &&
            in.brake < kPedalReleased) {
            state_ = State::Off;
            tap_ = false; // the button must not set it again
            return Change::PulledAway;
        }
        if (let_go && tap_) {
            tap_ = false;
            if (held_ + dt >= kTap) return Change::None;
            if (state_ == State::On) {
                state_ = State::Off;
                return Change::Released;
            }
            if (state_ == State::Off && stands) {
                state_ = State::On;
                guessed_ = false;
                return Change::Set;
            }
        }
        return Change::None;
    }
    // The player gets out, and pulls it if the car stands. Whether it is on.
    bool leave(float speed) {
        if (std::fabs(speed) < kStandstillSpeed) state_ = State::On;
        return state_ == State::On;
    }
    void release() noexcept { state_ = State::Off; tap_ = guessed_ = false; }

    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] bool on() const noexcept { return state_ == State::On; }
    [[nodiscard]] bool holds() const noexcept { return state_ != State::Off; } // rather too long than a car that rolls away

private:
    static constexpr float kTap = 0.4f;          // seconds; longer it is only held
    static constexpr float kEngineStands = 0.1f; // of idle
    State state_{State::Unknown};
    bool button_{true}; // held since before the player got in: not a press
    bool tap_{};
    bool guessed_{}; // on only because the engine stood
    float held_{};
};

// How the last cars were left.
template<typename Id>
class HandbrakeMemory {
public:
    static constexpr std::size_t kCars = 8;
    struct Car {
        Id id{};
        bool on{};
        bool ours{}; // set by the mod's handbrake; otherwise only by the game's, and off again when the player gets in
        bool stalled{}; // its engine was dead
        bool ran{};     // the player had its engine running, see theft.hpp
    };
    void remember(const Id& id, bool on, bool ours = true, bool stalled = false, bool ran = false) {
        forget(id);
        if (cars_.size() >= kCars) cars_.erase(cars_.begin());
        cars_.push_back({id, on, ours, stalled, ran});
    }
    void forget(const Id& id) {
        std::erase_if(cars_, [&](const Car& car) { return car.id == id; });
    }
    [[nodiscard]] std::optional<bool> find(const Id& id) const {
        for (const auto& car : cars_) if (car.id == id) return car.on;
        return std::nullopt;
    }
    [[nodiscard]] bool left_stalled(const Id& id) const {
        for (const auto& car : cars_) if (car.id == id) return car.stalled;
        return false;
    }
    [[nodiscard]] bool has_run(const Id& id) const {
        for (const auto& car : cars_) if (car.id == id) return car.ran;
        return false;
    }
    // The player gets in. Nothing for a car that the mod's handbrake did not work.
    std::optional<bool> take(const Id& id) {
        std::optional<bool> left;
        for (const auto& car : cars_) if (car.id == id && car.ours) left = car.on;
        forget(id);
        return left;
    }
    void clear() { cars_.clear(); }
    [[nodiscard]] const std::vector<Car>& cars() const noexcept { return cars_; }

private:
    std::vector<Car> cars_; // the oldest first
};

} // namespace trans
