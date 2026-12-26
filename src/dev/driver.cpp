#include "dev/driver.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace dev {
namespace {

constexpr float kTap = 0.1f;        // seconds
constexpr float kShiftAgain = 0.35f;
constexpr float kSteerGain = 2.2f;  // full lock at 26 degrees off, at a walking pace

} // namespace

const char* Driver::step_name() const noexcept {
    return step_ >= 0 && step_ < static_cast<int>(script_.steps.size()) ? script_.steps[step_].name.c_str() : "-";
}

float Driver::progress() const noexcept {
    return path_.size() < 2 ? 0.0f : static_cast<float>(nearest_) / static_cast<float>(path_.size() - 1);
}

void Driver::start(Script script, std::vector<PathPoint> path, const CarState& car) {
    script_ = std::move(script);
    path_ = std::move(path);
    held_ = {};
    gas_ = Gas::Fixed;
    gas_value_ = 0.0f;
    gas_share_ = false;
    fixed_steer_ = false;
    nearest_ = 0;
    speed_ = car.speed;
    line_x_ = car.x;
    line_y_ = car.y;
    line_ahead_x_ = car.ahead_x;
    line_ahead_y_ = car.ahead_y;
    step_ = 0;
    const bool ready = !script_.steps.empty() && (script_.steering != Steering::Path || (path_.size() > 1 && car.placed));
    state_ = ready ? State::Running : State::Failed;
    if (ready) enter();
}

void Driver::enter() {
    const auto& s = script_.steps[step_];
    time_ = 0.0f;
    held_.up = s.up;
    held_.down = s.down;
    held_.start = s.start;
    tap_ = s.up || s.down || s.start ? kTap : 0.0f;
    shift_wait_ = 0.0f;
    if (s.look) held_.look = *s.look;
    if (s.brake) held_.brake = *s.brake;
    if (s.clutch) held_.clutch = *s.clutch;
    if (s.handbrake) held_.handbrake = *s.handbrake;
    if (s.steer) { held_.steer = *s.steer; fixed_steer_ = true; }
    if (s.steer_auto) fixed_steer_ = false;
    if (s.gas != Gas::Keep) {
        gas_ = s.gas;
        gas_value_ = s.gas_value;
        gas_share_ = s.gas_share;
        trim_ = 0.0f;
    }
}

bool Driver::met(const Condition& c, const CarState& car) const {
    float value = 0.0f;
    switch (c.quantity) {
    case Quantity::Time: value = time_; break;
    case Quantity::Rpm: value = car.rpm; break;
    case Quantity::Wheel: value = car.wheel_rpm; break;
    case Quantity::Speed: value = car.speed; break;
    case Quantity::Gear: value = static_cast<float>(car.gear); break;
    case Quantity::Stalled: value = car.stalled ? 1.0f : 0.0f; break;
    case Quantity::Engagement: value = 1.0f - car.engagement; break; // the pedal, as in "clutch in"
    case Quantity::Done: value = progress(); break;
    }
    const float limit = c.share ? c.value * car.max_rpm : c.value;
    if (c.share && car.max_rpm <= 0.0f) return false;
    switch (c.compare) {
    case Compare::Above: return value > limit;
    case Compare::Below: return value < limit;
    case Compare::Equal: return std::fabs(value - limit) < 0.01f;
    }
    return false;
}

void Driver::work_gas(float dt, const CarState& car) {
    float wanted = 0.0f, now = 0.0f, gain = 0.0f;
    switch (gas_) {
    case Gas::Keep: return;
    case Gas::Fixed: held_.gas = gas_value_; return;
    case Gas::Revs:
    case Gas::Match:
        wanted = gas_ == Gas::Match ? gas_value_ * car.wheel_rpm : gas_share_ ? gas_value_ * car.max_rpm : gas_value_;
        now = car.rpm;
        gain = 6.0f / std::max(car.max_rpm, 1000.0f);
        break;
    case Gas::Speed:
    case Gas::PathSpeed:
        wanted = gas_ == Gas::Speed ? gas_value_ : path_.empty() ? 0.0f : path_[nearest_].speed;
        now = car.speed;
        gain = 0.25f;
        break;
    }
    const float error = (wanted - now) * gain;
    trim_ = std::clamp(trim_ + error * dt * 0.8f, -0.2f, 0.7f);
    const float pedal = error + trim_;
    held_.gas = std::clamp(pedal, 0.0f, 1.0f);
    if (gas_ == Gas::Speed || gas_ == Gas::PathSpeed) held_.brake = std::clamp((-pedal - 0.3f) * 0.8f, 0.0f, 1.0f);
}

void Driver::work_gears(float dt, const CarState& car) {
    tap_ -= dt;
    if (tap_ <= 0.0f) held_.up = held_.down = held_.start = false;
    const auto& s = script_.steps[step_];
    shift_wait_ -= dt;
    const int now = car.gear == 0 ? car.going_in : car.gear;
    if (!s.gear || now == *s.gear || shift_wait_ > 0.0f) return;
    (now < *s.gear ? held_.up : held_.down) = true;
    tap_ = kTap;
    shift_wait_ = kShiftAgain;
}

// Pure pursuit: turns towards a point some way ahead on the line or path.
float Driver::steer(const CarState& car) {
    const float look = std::max(7.0f, car.speed * 0.7f);
    float to_x = line_ahead_x_, to_y = line_ahead_y_;
    if (script_.steering == Steering::Path) {
        // Only forwards and not far, so that a path that crosses itself does not catch the car.
        const auto distance = [&](std::size_t i) { return std::hypot(path_[i].x - car.x, path_[i].y - car.y); };
        const auto last = std::min(path_.size(), nearest_ + 60);
        for (std::size_t i = nearest_ + 1; i < last; ++i)
            if (distance(i) <= distance(nearest_)) nearest_ = i;
        std::size_t ahead = nearest_;
        while (ahead + 1 < path_.size() && distance(ahead) < look) ++ahead;
        to_x = path_[ahead].x - car.x;
        to_y = path_[ahead].y - car.y;
    } else if (car.placed) {
        const float along = (car.x - line_x_) * line_ahead_x_ + (car.y - line_y_) * line_ahead_y_;
        const float direction = car.gear < 0 ? -1.0f : 1.0f;
        to_x = (line_x_ + line_ahead_x_ * (along + direction * look) - car.x) * direction;
        to_y = (line_y_ + line_ahead_y_ * (along + direction * look) - car.y) * direction;
    }
    // Positive when the point is to the right of the nose.
    const float right = car.ahead_y * to_x - car.ahead_x * to_y;
    const float forward = car.ahead_x * to_x + car.ahead_y * to_y;
    const float angle = std::atan2(right, forward);
    const float steer = angle * kSteerGain / (1.0f + car.speed / 25.0f);
    return std::clamp(car.gear < 0 ? -steer : steer, -1.0f, 1.0f);
}

Controls Driver::update(float dt, const CarState& car) {
    if (!running()) return {};
    const float before = std::exchange(speed_, car.speed);
    if (hit_something(before, car.speed, dt)) {
        state_ = State::Crashed;
        return {};
    }
    time_ += dt;
    const auto& now = script_.steps[step_];
    const bool over = time_ >= now.max;
    const bool reached = !now.until.empty() &&
        std::all_of(now.until.begin(), now.until.end(), [&](const Condition& c) { return met(c, car); });
    if (over && !reached && !now.until.empty()) {
        state_ = State::Failed;
        return {};
    }
    if (reached || over) {
        if (step_ + 1 == static_cast<int>(script_.steps.size())) {
            state_ = State::Finished;
            return {};
        }
        ++step_;
        enter();
    } else {
        work_gears(dt, car);
    }
    if (time_ == 0.0f && script_.steps[step_].gear) work_gears(0.0f, car);
    work_gas(dt, car);
    if (!fixed_steer_) held_.steer = script_.steering == Steering::None ? 0.0f : past_dead_zone(steer(car));
    else if (script_.steering == Steering::Path) (void)steer(car); // keeps its place on the path
    return held_;
}

} // namespace dev
