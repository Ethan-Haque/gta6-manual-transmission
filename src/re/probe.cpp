#include "re/probe.hpp"

#include <iterator>

namespace re {
namespace {

struct Step {
    ProbePhase phase;
    float seconds;
    float max_speed; // m/s; above this the step ends early
};

// Every test is followed by a settle step, which holds the car until it has stopped.
constexpr Step kSteps[]{
    {ProbePhase::Baseline, 1.5f, 1000.0f}, {ProbePhase::ClutchOpen, 2.5f, 2.5f}, {ProbePhase::Settle, 1.5f, 1000.0f},
    {ProbePhase::RpmWrite, 1.5f, 2.5f},    {ProbePhase::Settle, 1.5f, 1000.0f},  {ProbePhase::PowerZero, 2.0f, 2.5f},
    {ProbePhase::Settle, 1.5f, 1000.0f},   {ProbePhase::Velocity, 1.0f, 4.0f},   {ProbePhase::Settle, 1.5f, 1000.0f},
    {ProbePhase::Burnout, 1.5f, 4.0f},     {ProbePhase::Settle, 1.5f, 1000.0f},
};
constexpr float kStoppedSpeed = 0.4f;
constexpr float kSettleTimeout = 6.0f;

} // namespace

const char* probe_phase_name(ProbePhase phase) {
    switch (phase) {
    case ProbePhase::Baseline: return "baseline";
    case ProbePhase::ClutchOpen: return "clutch_open";
    case ProbePhase::RpmWrite: return "rpm_write";
    case ProbePhase::PowerZero: return "power_zero";
    case ProbePhase::Velocity: return "velocity";
    case ProbePhase::Burnout: return "burnout";
    case ProbePhase::Settle: return "settle";
    case ProbePhase::Done: return "done";
    case ProbePhase::Aborted: return "aborted";
    }
    return "?";
}

void Probe::start() {
    step_ = 0;
    time_ = 0.0f;
    phase_ = kSteps[0].phase;
}

void Probe::abort() {
    if (active()) phase_ = ProbePhase::Aborted;
}

void Probe::next() {
    ++step_;
    time_ = 0.0f;
    phase_ = step_ < static_cast<int>(std::size(kSteps)) ? kSteps[step_].phase : ProbePhase::Done;
}

ProbeActions Probe::update(float dt, float speed) {
    if (active()) {
        time_ += dt;
        const Step& step = kSteps[step_];
        if (phase_ == ProbePhase::Settle) {
            if (time_ >= step.seconds && speed < kStoppedSpeed) next();
            else if (time_ >= kSettleTimeout) abort(); // the car will not stop: a slope or a push
        } else if (time_ >= step.seconds || speed > step.max_speed) {
            next();
        }
    }

    ProbeActions actions;
    switch (phase_) {
    case ProbePhase::ClutchOpen: actions.write_clutch = true; actions.throttle = 1.0f; break;
    case ProbePhase::RpmWrite: actions.write_rpm = true; break;
    case ProbePhase::PowerZero: actions.power_zero = true; actions.throttle = 1.0f; break;
    case ProbePhase::Velocity: actions.nudge_back = true; break;
    case ProbePhase::Burnout: actions.burnout = true; actions.throttle = 1.0f; break;
    case ProbePhase::Settle: actions.handbrake = true; break;
    case ProbePhase::Baseline: break;
    case ProbePhase::Done:
    case ProbePhase::Aborted: actions.override_pedals = false; break;
    }
    return actions;
}

} // namespace re
