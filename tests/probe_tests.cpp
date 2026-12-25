#include "test.hpp"

#include "re/probe.hpp"

using namespace re;

namespace {
constexpr float kDt = 1.0f / 60.0f;
bool idle(const ProbeActions& a) {
    return !a.override_pedals && a.throttle == 0.0f && !a.handbrake && !a.write_clutch && !a.write_rpm &&
        !a.power_zero && !a.nudge_back && !a.burnout;
}
} // namespace

TEST(probe_runs_every_phase_and_lets_go) {
    Probe probe;
    CHECK(!probe.active());
    probe.start();
    bool clutch = false, rpm = false, power = false, velocity = false, burnout = false;
    ProbeActions a;
    float t = 0;
    for (; probe.active() && t < 60.0f; t += kDt) {
        a = probe.update(kDt, 0.0f);
        clutch |= a.write_clutch;
        rpm |= a.write_rpm;
        power |= a.power_zero;
        velocity |= a.nudge_back;
        burnout |= a.burnout;
    }
    CHECK(clutch && rpm && power && velocity && burnout);
    CHECK(probe.phase() == ProbePhase::Done);
    CHECK(t < 25.0f);
    CHECK(idle(a));
}

TEST(probe_cuts_throttle_when_the_car_drives_off) {
    Probe probe;
    probe.start();
    ProbeActions a;
    while (probe.phase() != ProbePhase::ClutchOpen) a = probe.update(kDt, 0.0f);
    CHECK_NEAR(a.throttle, 1.0f, 1e-6f);
    a = probe.update(kDt, 3.0f);
    CHECK(probe.phase() == ProbePhase::Settle);
    CHECK_NEAR(a.throttle, 0.0f, 1e-6f);
    CHECK(a.handbrake);
    CHECK(!a.write_clutch);
    // It waits for the car to stop, and gives up if it never does.
    for (float t = 0; t < 3.0f; t += kDt) probe.update(kDt, 3.0f);
    CHECK(probe.phase() == ProbePhase::Settle);
    for (float t = 0; t < 4.0f; t += kDt) a = probe.update(kDt, 3.0f);
    CHECK(probe.phase() == ProbePhase::Aborted);
    CHECK(idle(a));
}
