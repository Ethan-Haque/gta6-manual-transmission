#include "trans/gearbox.hpp"

#include "trans/downshift.hpp"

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
    extra_tap_ = early_left_ = 0.0f;
    auto_open_ = gas_used_ = false;
    fresh_ = true;
    since_clutch_ = 99.0f;
    forget_pending();
    top_speed_ = config_.top_speed;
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
    // After a shift without the pedal the lever is between two gears, not in a neutral the player asked for.
    int from = gear_ != kNeutral ? gear_ : pending_ != kNeutral ? pending_ : missed_from_;
    // After a rushed shift the same tap again means the same gear, and the other way the one it came from.
    if (rushed_ && ((input.shift_up && pending_ > origin_) || (input.shift_down && pending_ < origin_))) from = origin_;
    int target = lever_ && pending_ != kNeutral ? pending_ : gear_;
    if (input.neutral) {
        target = kNeutral;
    } else if (input.select != kNoGear) {
        if (input.select > top) return Event::None; // this car has no such gear
        target = input.select;
    } else if (input.shift_up) {
        const bool to_first = config_.reverse_to_first && (config_.auto_clutch || clutch_ready);
        target = from == kReverse ? (to_first ? 1 : kNeutral) : std::min(from + 1, top);
    } else if (input.shift_down) {
        if (from == kNeutral) {
            target = kReverse;
        } else if (from > 0) {
            const bool to_first = config_.straight_to_first && std::fabs(vehicle.speed) < kFirstSpeed && (config_.auto_clutch || clutch_ready);
            target = to_first && from > 1 ? 1 : from - 1;
            if (config_.ignore_extra_tap && target < from - 1) extra_tap_ = kExtraTap;
        }
    }
    // Sliding sideways or rolling backwards it slips in at any speed.
    if (target == kReverse && gear_ != kReverse && too_fast_for_reverse(vehicle))
        return Event::TooFastForReverse;
    if (target != kNeutral && target == pending_ && lever_) return Event::None; // on its way already
    if (target == gear_) {
        forget_pending();
        return Event::None;
    }
    // Without a pedal nobody can mean this, or save it.
    if (config_.auto_clutch && target > 0 && (from <= kNeutral || target < from) && target <= kMaxGears && vehicle.gear_rpm[target] > kOverRev)
        return Event::TooFastForGear;

    // Pulling it out of gear into neutral needs no clutch; selecting a gear does.
    if (target != kNeutral && !clutch_ready) {
        if (!config_.auto_clutch) return try_clutchless(target, input, vehicle);
        auto_clutch_timer_ = config_.auto_clutch_time;
        auto_shift_ = true;
    }
    if (target != kNeutral && vehicle.lever_time > 0.0f) {
        move_lever(target, vehicle.lever_time, true);
        return Event::None; // it has not gone in yet
    }
    gear_ = target;
    lug_timer_ = 0.0f;
    forget_pending();
    return Event::Shifted;
}

Event Gearbox::start_shift(const DriverInput& input, const VehicleSnapshot& vehicle, bool clutch_ready) {
    early_left_ = 0.0f;
    const Event event = try_shift(input, vehicle, clutch_ready);
    if (clutch_ready || (event != Event::ShiftRefused && event != Event::OnTheGas)) return event;
    early_ = input;
    early_left_ = kEarlyShift;
    early_event_ = event;
    return Event::None;
}

// In gear the engine turns with the wheels, so its revs can never fit the next gear already: the lever first comes
// out into neutral, and the gear goes in when the revs get there.
Event Gearbox::try_clutchless(int target, const DriverInput& input, const VehicleSnapshot& vehicle) {
    if (!config_.clutchless_shifts || !vehicle.free_revs || stalled_ || vehicle.game_rpm < 0.0f || target <= 0 || target > kMaxGears)
        return Event::ShiftRefused;
    const float wanted = vehicle.gear_rpm[target];
    if (!(wanted > config_.idle_rpm)) return Event::ShiftRefused; // pulling away needs the clutch
    if (wanted > 1.0f) return Event::TooFastForGear;
    if (gear_ != kNeutral && input.throttle > kClutchlessThrottle) return Event::OnTheGas;
    move_lever(target, kClutchlessLever * vehicle.lever_time, false);
    return Event::None; // it has not gone in yet
}

void Gearbox::move_lever(int target, float seconds, bool with_clutch) noexcept {
    if (gear_ != kNeutral) origin_ = gear_;
    else if (origin_ == kNeutral) origin_ = missed_from_;
    gear_ = kNeutral;
    lug_timer_ = 0.0f;
    pending_ = target;
    pending_time_ = 0.0f;
    lever_ = with_clutch;
    rushed_ = gap_known_ = false;
    lever_left_ = std::clamp(seconds, 0.0f, 1.0f); // also NaN: 0
    lever_grace_ = since_clutch_ + kLeverGrace;    // a shift just after letting go still counts, with a quick lever
}

bool Gearbox::revs_meet(const VehicleSnapshot& vehicle) noexcept {
    const float wanted = pending_ > 0 ? vehicle.gear_rpm[pending_] : 0.0f; // reverse always needs the clutch
    if (stalled_ || !(wanted > 0.0f) || !(vehicle.game_rpm >= 0.0f)) {
        gap_known_ = false;
        return false;
    }
    const float gap = vehicle.game_rpm - wanted;
    const bool passed = gap_known_ && (gap > 0.0f) != (gap_ > 0.0f);
    gap_ = gap;
    gap_known_ = true;
    return passed || std::fabs(gap) <= kCleanMatch;
}

Event Gearbox::update_pending(float dt, const VehicleSnapshot& vehicle, bool clutch_ready) {
    if (missed_from_ != kNeutral && std::fabs(vehicle.speed) < kForgetMiss) missed_from_ = kNeutral;
    if (pending_ == kNeutral) return Event::None;
    lever_left_ -= dt;
    if (lever_) {
        if (config_.lever_grind && !config_.auto_clutch && since_clutch_ > lever_grace_ && lever_left_ > 0.0f) {
            lever_ = false;
            rushed_ = true;
            return Event::Rushed;
        }
        if (lever_left_ > 0.0f) return Event::None;
        gear_ = pending_;
        lug_timer_ = 0.0f;
        if (config_.auto_clutch) auto_clutch_timer_ = config_.auto_clutch_time;
        forget_pending();
        return Event::Shifted;
    }
    if (config_.auto_clutch) {
        forget_pending();
        return Event::None;
    }
    // Pressing the clutch after all puts a rushed gear in at once.
    const bool meet = revs_meet(vehicle);
    if (rushed_) clutch_ready = since_clutch_ <= 0.0f; // pressed again, not still counting from before
    if (rushed_ && pending_ == kReverse && too_fast_for_reverse(vehicle)) {
        forget_pending();
        return Event::None;
    }
    if (!rushed_ && clutch_ready && !(meet && lever_left_ <= 0.0f)) {
        // The clutch came after the shift: just behind it is as good as with it, later is too late.
        if (pending_time_ + dt > kEarlyShift) {
            const int origin = origin_;
            forget_pending();
            missed_from_ = origin;
            return Event::ShiftRefused;
        }
        if (lever_left_ > 0.0f) {
            lever_ = true;
            lever_grace_ = since_clutch_ + kLeverGrace;
            return Event::None;
        }
    }
    if (lever_left_ <= 0.0f && (clutch_ready || meet)) {
        gear_ = pending_;
        lug_timer_ = 0.0f;
        forget_pending();
        return Event::Shifted;
    }
    if (rushed_) return Event::None;
    pending_time_ += dt;
    if (pending_time_ < kClutchlessTime || lever_left_ > 0.0f) return Event::None;
    const int origin = origin_;
    forget_pending();
    missed_from_ = origin;
    return Event::Ground;
}

GearboxOutput Gearbox::update(float dt, const DriverInput& input, const VehicleSnapshot& vehicle) {
    if (top_speed_ < 0.0f) top_speed_ = config_.top_speed;
    dt = std::clamp(dt, 0.0f, 0.25f);
    top_speed_ = std::max(top_speed_, std::fabs(vehicle.speed));

    GearboxOutput out;
    const float pedal = config_.auto_clutch ? 0.0f : std::clamp(input.clutch_pedal, 0.0f, 1.0f);
    const float throttle = std::clamp(input.throttle, 0.0f, 1.0f);
    const int top = top_gear(vehicle);
    if (vehicle.game_top_gear > 0) { // the box has got fewer gears while driving: a setting was changed
        gear_ = std::min(gear_, top);
        pending_ = std::min(pending_, top);
    }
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

    if (config_.auto_clutch) early_left_ = 0.0f; // the setting was changed
    extra_tap_ = std::max(0.0f, extra_tap_ - dt);
    const bool other_shift = input.shift_up || input.neutral || input.select != kNoGear;
    const bool left_out = input.shift_down && !other_shift && extra_tap_ > 0.0f;
    if (left_out || other_shift) extra_tap_ = 0.0f;
    if (other_shift || (input.shift_down && !left_out)) {
        out.event = start_shift(input, vehicle, clutch_ready);
    } else if (early_left_ > 0.0f && early_left_ >= dt && clutch_ready) { // not a frame longer
        out.event = start_shift(early_, vehicle, true);
    } else {
        out.event = update_pending(dt, vehicle, clutch_ready);
        if (early_left_ > 0.0f && (early_left_ -= dt) <= 0.0f && out.event == Event::None) out.event = early_event_;
    }

    if ((config_.auto_clutch || !config_.stalling || vehicle.no_engine) && stalled_) { // found off, or stalled before the setting was changed
        stalled_ = false;
        out.event = Event::Started;
    }
    if (throttle < kStartGas) gas_used_ = false;
    // The clutch has to be in now: just let go, a stalling engine would start again with the clutch out.
    const bool by_gas = config_.start_with_gas && stalled_ && !gas_used_ && throttle >= kStartGas && (gear_ == kNeutral || since_clutch_ <= 0.0f);
    if (by_gas) {
        gas_used_ = true;
        stalled_ = false;
        lug_timer_ = 0.0f;
        out.event = Event::Started;
    } else if (input.engine_start && stalled_) {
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
    const bool stalling = config_.stalling && !config_.auto_clutch && !vehicle.no_engine;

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

    if (out.event == Event::Stalled) gas_used_ = false;

    float rpm = 0.0f;
    if (!stalled_) {
        // With the clutch open the engine revs freely with the throttle. When it is closed
        // it follows the game's RPM if known, otherwise the wheel speed.
        const float free_rev = config_.idle_rpm + throttle * (1.0f - config_.idle_rpm);
        const float coupled_rpm = vehicle.game_rpm >= 0.0f ? vehicle.game_rpm : coupled;
        rpm = std::max(config_.idle_rpm, engagement * coupled_rpm + (1.0f - engagement) * free_rev);
    }

    out.gear = gear_;
    out.pending = pending_;
    out.lever = pending_ != kNeutral && lever_;
    out.engagement = engagement;
    out.rpm = std::clamp(rpm, 0.0f, 1.0f);
    out.auto_shift = auto_shift_;
    out.engine_on = !stalled_;
    out.shift_light = gear_ > 0 && out.rpm >= (vehicle.redline > 0.0f ? vehicle.redline : config_.shift_light_rpm);
    return out;
}

} // namespace trans
