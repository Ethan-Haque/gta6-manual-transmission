#pragma once

#include <algorithm>
#include <cmath>
#include <utility>

// Tells when the game has the controls though the world goes on and the player sits at the wheel: a mod shop, a Pay 'n' Spray, a
// scene, the slow-motion shot of a crash. Also how slow the world is. Pure logic, unit tested.
namespace game_state {

struct Signals {
    bool interior{};          // the player is inside a building
    bool car_held{};          // the game gives the car no pedals and pulls its handbrake
    bool game_brakes{};       // the game gives the car no throttle and brakes
    bool braking{};           // the player's own pedal does that
    bool gameplay_cam{true};  // the ordinary camera
    bool cinematic_cam{};     // also while driving, when the player picks that view
    float frame_time{-1.0f};  // seconds that passed in the game in the last frame, negative when unknown
    float script_scale{-1.0f}; // how slow the scripts set the world, negative when unknown
};

class ControlGate {
public:
    static constexpr float kSlow = 0.8f, kNormal = 0.9f; // slow below the first, until above the second
    static constexpr float kReturn = 0.15f;              // seconds the player must have the controls again
    static constexpr float kSmooth = 0.1f;               // seconds
    static constexpr float kHeld = 0.6f;                 // seconds the game brakes a car before it counts: at a garage door it does for 0.33
    static constexpr float kHitch = 0.1f;                // the game cuts such a frame short, which is not slow motion
    static constexpr float kSlowest = 0.05f;
    static constexpr float kWheelScale = 0.1f, kWheelMargin = 0.02f; // of the scripts, with a wheel of the game open; shots have 0.2 and more

    // `dt`: real seconds. True while the game has the controls.
    bool update(const Signals& s, float dt) noexcept {
        measure(s.frame_time, dt);
        scale_seen_ = scale_seen_ || std::abs(s.script_scale - 1.0f) < kWheelMargin; // else the native is not understood
        wheel_open_ = scale_seen_ && std::abs(s.script_scale - kWheelScale) < kWheelMargin;
        // A native that has never seen the ordinary camera is not understood: the mod must not stay off because of it.
        cam_seen_ = cam_seen_ || s.gameplay_cam;
        // The menu of a mod shop, which a scripted camera always leads to. By itself a held car is nothing: the game holds one in the
        // same way on a slope, and in a garage while the player gets in or out. In a Pay 'n' Spray it brakes the car instead, for
        // seconds from the moment it rolls in; once that counts, the player's own brake does not end it.
        const bool shop = (s.car_held && scene_) || (s.game_brakes && (scene_ || !s.braking));
        held_ = s.interior && shop ? held_ + dt : 0.0f;
        const bool scripted = cam_seen_ && !s.gameplay_cam && !s.cinematic_cam;
        const bool scene = scripted || held_ >= kHeld || (scene_ && held_ > 0.0f);
        // Neither is enough alone: the player may drive in the cinematic view, and the game's wheels slow time too.
        const bool shot = slow_ && s.cinematic_cam;
        if (scene || shot) {
            scene_ = (taken_ && scene_) || scene;
            taken_ = true;
            back_ = 0.0f;
        } else if (taken_ && (back_ += dt) >= kReturn) {
            taken_ = false;
            after_scene_ = std::exchange(scene_, false);
        }
        return taken_;
    }

    [[nodiscard]] bool taken() const noexcept { return taken_; }
    // Whether it was more than the shot of a crash the last time: the car may stand elsewhere, or roll another way.
    [[nodiscard]] bool after_scene() const noexcept { return after_scene_; }
    // The radio or weapon wheel is open: the player drives on, but the buttons and the mouse wheel are the game's.
    [[nodiscard]] bool wheel_open() const noexcept { return wheel_open_; }
    [[nodiscard]] bool slow() const noexcept { return slow_; }
    // Game seconds per real one: 1 unless time is slow.
    [[nodiscard]] float time_scale() const noexcept { return slow_ ? std::clamp(scale_, kSlowest, 1.0f) : 1.0f; }
    // Of this slow motion, or the last one.
    [[nodiscard]] float slowest() const noexcept { return slowest_; }

private:
    void measure(float frame_time, float dt) noexcept {
        if (!(frame_time >= 0.0f) || dt <= 0.0f || dt > kHitch) return;
        scale_ += (frame_time / dt - scale_) * std::min(dt / kSmooth, 1.0f);
        measured_ += dt;
        time_seen_ = time_seen_ || (measured_ >= 5.0f * kSmooth && scale_ > kNormal && scale_ < 1.1f);
        if (!time_seen_) return; // not understood either
        const bool slow = scale_ < (slow_ ? kNormal : kSlow);
        if (slow) slowest_ = slow_ ? std::min(slowest_, scale_) : scale_;
        slow_ = slow;
    }

    bool cam_seen_{}, time_seen_{}, taken_{}, scene_{}, after_scene_{}, slow_{}, scale_seen_{}, wheel_open_{};
    float back_{}, held_{}, scale_{1.0f}, slowest_{1.0f}, measured_{};
};

} // namespace game_state
