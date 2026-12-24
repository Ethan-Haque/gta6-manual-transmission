#include "test.hpp"

#include "trans/gearbox.hpp"

#include <string_view>

using namespace trans;

namespace {
constexpr float kDt = 1.0f / 60.0f;

DriverInput clutch_in() { DriverInput i; i.clutch_pedal = 1.0f; return i; }
DriverInput up(float pedal = 1.0f) { DriverInput i; i.shift_up = true; i.clutch_pedal = pedal; return i; }
DriverInput down(float pedal = 1.0f) { DriverInput i; i.shift_down = true; i.clutch_pedal = pedal; return i; }
VehicleSnapshot at(float speed) { VehicleSnapshot v; v.speed = speed; return v; }

GearboxOutput run_for(Gearbox& box, float seconds, const DriverInput& input, const VehicleSnapshot& vehicle) {
    GearboxOutput out;
    for (float t = 0; t < seconds; t += kDt) {
        out = box.update(kDt, input, vehicle);
        if (out.event == Event::Stalled) return out;
    }
    return out;
}
} // namespace

TEST(starts_in_neutral_with_engine_running) {
    Gearbox box;
    box.reset();
    const auto out = box.update(kDt, {}, at(0));
    CHECK_EQ(out.gear, kNeutral);
    CHECK(out.engine_on);
    CHECK_NEAR(out.engagement, 0.0f, 1e-6f); // neutral: nothing reaches the wheels
}

TEST(shifting_needs_the_clutch) {
    Gearbox box;
    box.reset();
    auto out = box.update(kDt, up(0.0f), at(0));
    CHECK_EQ(out.event, Event::ShiftRefused);
    CHECK_EQ(out.gear, kNeutral);
    out = box.update(kDt, up(0.3f), at(0)); // below clutch_shift_threshold
    CHECK_EQ(out.event, Event::ShiftRefused);
    out = box.update(kDt, up(1.0f), at(0));
    CHECK_EQ(out.event, Event::Shifted);
    CHECK_EQ(out.gear, 1);
}

TEST(sequential_up_and_down_through_the_box) {
    GearboxConfig cfg;
    cfg.top_gear = 5;
    Gearbox box(cfg);
    box.reset();
    for (int g = 1; g <= 5; ++g) CHECK_EQ(box.update(kDt, up(), at(10)).gear, g);
    CHECK_EQ(box.update(kDt, up(), at(10)).gear, 5); // stays in top
    for (int g = 4; g >= 1; --g) CHECK_EQ(box.update(kDt, down(), at(10)).gear, g);
    CHECK_EQ(box.update(kDt, down(), at(1)).gear, kNeutral);
}

TEST(game_top_gear_overrides_config) {
    Gearbox box;
    box.reset();
    VehicleSnapshot v = at(10);
    v.game_top_gear = 3;
    for (int i = 0; i < 8; ++i) box.update(kDt, up(), v);
    CHECK_EQ(box.gear(), 3);
}

TEST(reverse_only_near_standstill) {
    Gearbox box;
    box.reset();
    auto out = box.update(kDt, down(), at(10));
    CHECK_EQ(out.event, Event::TooFastForReverse);
    CHECK_EQ(out.gear, kNeutral);
    out = box.update(kDt, down(), at(0.5f));
    CHECK_EQ(out.gear, kReverse);
    out = box.update(kDt, up(), at(0));
    CHECK_EQ(out.gear, kNeutral); // R -> N -> 1
    out = box.update(kDt, up(), at(0));
    CHECK_EQ(out.gear, 1);
}

TEST(reverse_goes_in_while_rolling_slowly) {
    Gearbox box;
    box.reset();
    auto slow = at(4.0f);
    slow.forward = 4.0f;
    CHECK_EQ(box.update(kDt, down(), slow).gear, kReverse);
}

TEST(neutral_key_needs_no_clutch) {
    Gearbox box;
    box.reset();
    box.update(kDt, up(), at(0));
    box.update(kDt, up(), at(10));
    DriverInput n;
    n.neutral = true;
    const auto out = box.update(kDt, n, at(10));
    CHECK_EQ(out.gear, kNeutral);
    CHECK_EQ(out.event, Event::Shifted);
}

TEST(dropping_the_clutch_at_standstill_stalls) {
    Gearbox box;
    box.reset();
    box.update(kDt, up(), at(0));
    const auto out = run_for(box, 1.0f, {}, at(0));
    CHECK_EQ(out.event, Event::Stalled);
    CHECK(!out.engine_on);
    CHECK(box.stalled());
    CHECK_NEAR(out.rpm, 0.0f, 1e-6f);
}

TEST(launch_with_throttle_does_not_stall) {
    Gearbox box;
    box.reset();
    box.update(kDt, up(), at(0));
    DriverInput launch;
    launch.throttle = 0.8f;
    const auto out = run_for(box, 1.0f, launch, at(0));
    CHECK(out.event != Event::Stalled);
    CHECK(!box.stalled());
}

TEST(slipping_clutch_does_not_stall) {
    Gearbox box;
    box.reset();
    box.update(kDt, up(), at(0));
    DriverInput half;
    half.clutch_pedal = 0.5f; // engagement 0.5 < stall_engagement
    run_for(box, 1.0f, half, at(0));
    CHECK(!box.stalled());
}

TEST(lugging_in_a_tall_gear_stalls) {
    GearboxConfig cfg;
    cfg.top_gear = 6;
    cfg.top_speed = 60.0f;
    Gearbox box(cfg);
    box.reset();
    for (int i = 0; i < 6; ++i) box.update(kDt, up(), at(3));
    CHECK_EQ(box.gear(), 6);
    // 3 m/s in 6th: wheel rpm 3/60 = 0.05 < stall_rpm.
    const auto out = run_for(box, 1.0f, {}, at(3));
    CHECK_EQ(out.event, Event::Stalled);
}

TEST(cruising_in_gear_does_not_stall) {
    GearboxConfig cfg;
    cfg.top_speed = 60.0f;
    Gearbox box(cfg);
    box.reset();
    box.update(kDt, up(), at(0));
    box.update(kDt, up(), at(15));
    // 15 m/s in 2nd of 6: band 20 m/s, wheel rpm 0.75.
    run_for(box, 2.0f, {}, at(15));
    CHECK(!box.stalled());
}

TEST(stalling_can_be_disabled) {
    GearboxConfig cfg;
    cfg.stalling = false;
    Gearbox box(cfg);
    box.reset();
    box.update(kDt, up(), at(0));
    run_for(box, 2.0f, {}, at(0));
    CHECK(!box.stalled());
}

TEST(restart_needs_clutch_or_neutral) {
    Gearbox box;
    box.reset();
    box.update(kDt, up(), at(0));
    run_for(box, 1.0f, {}, at(0));
    CHECK(box.stalled());

    DriverInput start;
    start.engine_start = true;
    auto out = box.update(kDt, start, at(0));
    CHECK_EQ(out.event, Event::StartRefused);
    CHECK(box.stalled());

    start.clutch_pedal = 1.0f;
    out = box.update(kDt, start, at(0));
    CHECK_EQ(out.event, Event::Started);
    CHECK(out.engine_on);
}

TEST(auto_clutch_shifts_without_pedal_and_ramps_back) {
    GearboxConfig cfg;
    cfg.auto_clutch = true;
    cfg.auto_clutch_time = 0.2f;
    Gearbox box(cfg);
    box.reset();
    auto out = box.update(kDt, up(0.0f), at(5));
    CHECK_EQ(out.event, Event::Shifted);
    CHECK_EQ(out.gear, 1);
    CHECK(out.engagement < 0.1f); // simulated clutch is down
    DriverInput throttle;
    throttle.throttle = 1.0f;
    out = run_for(box, 0.3f, throttle, at(5));
    CHECK_NEAR(out.engagement, 1.0f, 1e-6f);
}

TEST(rpm_estimate_without_game_rpm) {
    GearboxConfig cfg;
    cfg.top_speed = 60.0f;
    Gearbox box(cfg);
    box.reset();
    DriverInput rev;
    rev.throttle = 1.0f;
    auto out = box.update(kDt, rev, at(0));
    CHECK_NEAR(out.rpm, 1.0f, 1e-4f); // free revving in neutral
    out = box.update(kDt, {}, at(0));
    CHECK_NEAR(out.rpm, cfg.idle_rpm, 1e-4f);
    box.update(kDt, up(), at(5));
    out = box.update(kDt, {}, at(5)); // 5 m/s in 1st of 6: band 10 m/s
    CHECK_NEAR(out.rpm, 0.5f, 1e-3f);
}

TEST(game_rpm_is_used_when_known_and_drives_shift_light) {
    Gearbox box;
    box.reset();
    box.update(kDt, up(), at(5));
    VehicleSnapshot v = at(5);
    v.game_rpm = 0.95f;
    const auto out = box.update(kDt, {}, v);
    CHECK_NEAR(out.rpm, 0.95f, 1e-6f);
    CHECK(out.shift_light);
}

TEST(top_speed_is_learned) {
    Gearbox box;
    box.reset();
    box.update(kDt, {}, at(80.0f));
    CHECK_NEAR(box.learned_top_speed(), 80.0f, 1e-4f);
}

TEST(gear_labels) {
    CHECK(std::string_view(gear_label(kReverse)) == "R");
    CHECK(std::string_view(gear_label(kNeutral)) == "N");
    CHECK(std::string_view(gear_label(6)) == "6");
    CHECK(std::string_view(gear_label(42)) == "?");
}

TEST(stalling_follows_the_real_wheel_speed_when_known) {
    Gearbox box;
    box.reset();
    box.update(kDt, up(), at(10));
    auto vehicle = at(10);
    vehicle.wheel_rpm = 0.5f;
    run_for(box, 1.0f, {}, vehicle);
    CHECK(!box.stalled());
    vehicle.wheel_rpm = 0.05f; // far below idle, whatever the speed estimate says
    run_for(box, 1.0f, {}, vehicle);
    CHECK(box.stalled());
}


TEST(reverse_says_too_fast_instead_of_blaming_the_clutch) {
    Gearbox box;
    box.reset(true);
    DriverInput down;
    down.clutch_pedal = 1.0f;
    down.shift_down = true;
    VehicleSnapshot v = at(5.0f);
    v.forward = 5.0f;
    CHECK_EQ(box.update(0.016f, down, v).event, Event::TooFastForReverse);
    CHECK_EQ(box.gear(), kNeutral);
    v.forward = -5.0f; // rolling backwards already
    CHECK_EQ(box.update(0.016f, down, v).event, Event::Shifted);
    CHECK_EQ(box.gear(), kReverse);
}

TEST(only_shifts_without_the_pedal_are_matched_automatically) {
    GearboxConfig cfg;
    cfg.auto_clutch = true;
    Gearbox box(cfg);
    box.reset();
    CHECK(!box.update(kDt, up(), at(10)).auto_shift);         // pedal used
    CHECK(box.update(kDt, up(0.0f), at(10)).auto_shift);      // no pedal
    CHECK(run_for(box, 1.0f, {}, at(20)).auto_shift);         // still matched once the clutch is back in
    CHECK(!box.update(kDt, clutch_in(), at(20)).auto_shift);  // the player takes over
    CHECK(!run_for(box, 0.5f, {}, at(20)).auto_shift);
}

TEST(shift_just_after_letting_go_of_the_clutch_still_counts) {
    Gearbox box;
    box.reset();
    box.update(kDt, clutch_in(), at(10));
    box.update(0.05f, {}, at(10));
    CHECK_EQ(box.update(0.05f, up(0.0f), at(10)).event, Event::Shifted);
    CHECK_EQ(box.gear(), 1);
    run_for(box, 0.3f, {}, at(10));
    CHECK_EQ(box.update(kDt, up(0.0f), at(10)).event, Event::ShiftRefused);
}

TEST(a_bit_of_gas_prevents_a_stall_but_none_does_not) {
    Gearbox box;
    box.reset();
    box.update(kDt, up(), at(0));
    DriverInput light;
    light.throttle = 0.2f;
    run_for(box, 3.0f, light, at(0));
    CHECK(!box.stalled());
    CHECK_EQ(run_for(box, 0.5f, {}, at(0)).event, Event::Stalled);
}

TEST(simulated_engine_decides_when_it_stalls) {
    Gearbox box;
    box.reset();
    box.update(kDt, up(), at(0));
    auto vehicle = at(0);
    vehicle.engine_simulated = true;
    run_for(box, 2.0f, {}, vehicle); // the timer is out of it
    CHECK(!box.stalled());
    vehicle.engine_died = true;
    const auto out = box.update(kDt, {}, vehicle);
    CHECK_EQ(out.event, Event::Stalled);
    CHECK(!out.engine_on);
}
