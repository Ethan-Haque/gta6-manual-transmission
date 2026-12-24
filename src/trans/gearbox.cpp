#include "trans/gearbox.hpp"

#include <algorithm>
#include <cmath>

namespace trans {

const char* gear_label(int gear) {
    static const char* const labels[] = {"R", "N", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"};
    if (gear < kReverse || gear > kMaxGears) return "?";
    return labels[gear + 1];
}

void Gearbox::reset(bool engine_running) {
    gear_ = kNeutral;
    stalled_ = !engine_running;
    lug_timer_ = 0.0f;
    auto_clutch_timer_ = 0.0f;
    auto_shift_ = false;
    auto_open_ = false;
    fresh_ = true;
    since_clutch_ = 99.0f;
    if (top_speed_ < 0.0f) top_speed_ = config_.top_speed;
}

int Gearbox::top_gear(const VehicleSnapshot& vehicle) const noexcept {
    const int top = vehicle.game_top_gear > 0 ? vehicle.game_top_gear : config_.top_gear;
    return std::clamp(top, 1, kMaxGears);
}

float Gearbox::wheel_rpm(float speed, int gear, int top_gear) const noexcept {
    if (gear == kNeutral) return 0.0f;
    const int g = gear == kReverse ? 1 : gear;
    const float top_speed = top_speed_ > 0.0f ? top_speed_ : config_.top_speed;
    // Each gear's speed band ends at top_speed * g / top: a simple, evenly spread box.
    const float band = top_speed * static_cast<float>(g) / static_cast<float>(top_gear);
    return band > 0.0f ? std::fabs(speed) / band : 0.0f;
}

Event Gearbox::try_shift(const DriverInput& input, const VehicleSnapshot& vehicle, bool clutch_ready) {
    const int top = top_gear(vehicle);
    int target = gear_;
    if (input.neutral) {
        target = kNeutral;
    } else if (input.shift_up) {
        target = gear_ == kReverse ? kNeutral : std::min(gear_ + 1, top);
    } else if (input.shift_down) {
        if (gear_ == kNeutral) {
            // Already rolling backwards it slips in at any speed.
            if (std::fabs(vehicle.speed) > config_.reverse_max_speed && vehicle.forward >= 0.0f) return Event::TooFastForReverse;
            target = kReverse;
        } else if (gear_ > 0) {
            target = gear_ - 1;
        }
    }
    if (target == gear_) return Event::None;

    // Pulling it out of gear into neutral needs no clutch; selecting a gear does.
    if (target != kNeutral && !clutch_ready) {
        if (!config_.auto_clutch) return Event::ShiftRefused;
        auto_clutch_timer_ = config_.auto_clutch_time;
        auto_shift_ = true;
    }
    gear_ = target;
    lug_timer_ = 0.0f;
    return Event::Shifted;
}

GearboxOutput Gearbox::update(float dt, const DriverInput& input, const VehicleSnapshot& vehicle) {
    if (top_speed_ < 0.0f) top_speed_ = config_.top_speed;
    dt = std::clamp(dt, 0.0f, 0.25f);
    top_speed_ = std::max(top_speed_, std::fabs(vehicle.speed));

    GearboxOutput out;
    const float pedal = config_.auto_clutch ? 0.0f : std::clamp(input.clutch_pedal, 0.0f, 1.0f);
    const float throttle = std::clamp(input.throttle, 0.0f, 1.0f);
    const int top = top_gear(vehicle);
    if (config_.auto_clutch && fresh_) {
        // No clutch to hold, so the car can wait in gear: first, or what suits the speed it already has.
        gear_ = vehicle.forward < -1.0f ? kNeutral : 1;
        while (gear_ > 0 && gear_ < top && wheel_rpm(vehicle.speed, gear_, top) > 0.8f) ++gear_;
    }
    fresh_ = false;
    if (pedal > 0.05f) auto_shift_ = false; // the player has taken over the clutch
    // A shift just after letting go still counts: the lever was already on its way.
    constexpr float kLateShift = 0.15f; // seconds
    since_clutch_ = pedal >= config_.clutch_shift_threshold ? 0.0f : since_clutch_ + dt;
    const bool clutch_ready = since_clutch_ <= (config_.auto_clutch ? 0.0f : kLateShift);

    if (input.shift_up || input.shift_down || input.neutral) out.event = try_shift(input, vehicle, clutch_ready);

    if (config_.auto_clutch && stalled_) { // stalled before the clutch was set to automatic
        stalled_ = false;
        out.event = Event::Started;
    }
    if (input.engine_start && stalled_) {
        if (gear_ == kNeutral || clutch_ready) {
            stalled_ = false;
            lug_timer_ = 0.0f;
            out.event = Event::Started;
        } else {
            out.event = Event::StartRefused;
        }
    }

    // A simulated clutch from auto_clutch ramps back in linearly over its time.
    float auto_pedal = 0.0f;
    if (auto_clutch_timer_ > 0.0f) {
        auto_pedal = config_.auto_clutch_time > 0.0f ? auto_clutch_timer_ / config_.auto_clutch_time : 0.0f;
        auto_clutch_timer_ = std::max(0.0f, auto_clutch_timer_ - dt);
    }
    const float coupled = vehicle.wheel_rpm >= 0.0f ? vehicle.wheel_rpm : wheel_rpm(vehicle.speed, gear_, top);
    if (config_.auto_clutch) {
        // Like a centrifugal clutch: open when the wheels would pull the engine below idle, until there is gas.
        const float open_below = config_.idle_rpm * (auto_open_ ? 1.0f : 0.8f);
        auto_open_ = coupled < open_below && throttle <= kAutoClutchThrottle;
        if (coupled < config_.idle_rpm) auto_shift_ = false; // pulling away: the clutch slips, nothing is matched
        if (auto_open_) auto_pedal = 1.0f;
    }
    const float engagement = gear_ == kNeutral ? 0.0f : 1.0f - std::max(pedal, auto_pedal);
    const bool stalling = config_.stalling && !config_.auto_clutch;

    if (vehicle.engine_simulated) {
        lug_timer_ = 0.0f;
        if (vehicle.engine_died && !stalled_ && stalling && gear_ != kNeutral) {
            stalled_ = true;
            out.event = Event::Stalled;
        }
    } else if (!stalled_ && stalling && gear_ != kNeutral && engagement >= config_.stall_engagement &&
        coupled < config_.stall_rpm && throttle < config_.launch_throttle) {
        lug_timer_ += dt;
        if (lug_timer_ >= config_.stall_time) {
            stalled_ = true;
            lug_timer_ = 0.0f;
            out.event = Event::Stalled;
        }
    } else {
        lug_timer_ = 0.0f;
    }

    float rpm = 0.0f;
    if (!stalled_) {
        // With the clutch open the engine revs freely with the throttle. When it is closed
        // it follows the game's RPM if known, otherwise the wheel speed.
        const float free_rev = config_.idle_rpm + throttle * (1.0f - config_.idle_rpm);
        const float coupled_rpm = vehicle.game_rpm >= 0.0f ? vehicle.game_rpm : coupled;
        rpm = std::max(config_.idle_rpm, engagement * coupled_rpm + (1.0f - engagement) * free_rev);
    }

    out.gear = gear_;
    out.engagement = engagement;
    out.rpm = std::clamp(rpm, 0.0f, 1.0f);
    out.auto_shift = auto_shift_;
    out.engine_on = !stalled_;
    out.shift_light = gear_ > 0 && out.rpm >= config_.shift_light_rpm;
    return out;
}

} // namespace trans
