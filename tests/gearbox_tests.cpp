#include "test.hpp"

#include "trans/character.hpp"
#include "trans/free_rev.hpp"
#include "trans/gearbox.hpp"

#include <algorithm>
#include <cstdio>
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
// Nothing happens at once: the clutch may be just behind. What comes of it when it is not.
Event refusal(Gearbox& box, DriverInput input, const VehicleSnapshot& vehicle) {
    const int gear = box.gear();
    Event event = box.update(kDt, input, vehicle).event;
    CHECK_EQ(event, Event::None);
    input.shift_up = input.shift_down = false;
    for (float t = 0.0f; t < kEarlyShift + 2.0f * kDt && event == Event::None; t += kDt) event = box.update(kDt, input, vehicle).event;
    CHECK_EQ(box.gear(), gear);
    return event;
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
    CHECK_EQ(refusal(box, up(0.0f), at(0)), Event::ShiftRefused);
    CHECK_EQ(refusal(box, up(0.3f), at(0)), Event::ShiftRefused); // below clutch_shift_threshold
    const auto out = box.update(kDt, up(1.0f), at(0));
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

TEST(reverse_is_refused_when_rolling_forwards_fast) {
    Gearbox box;
    box.reset();
    auto fast = at(12.0f);
    fast.forward = 12.0f;
    auto out = box.update(kDt, down(), fast);
    CHECK_EQ(out.event, Event::TooFastForReverse);
    CHECK_EQ(out.gear, kNeutral);
    out = box.update(kDt, down(), at(0.5f));
    CHECK_EQ(out.gear, kReverse);
    out = box.update(kDt, up(), at(0));
    CHECK_EQ(out.gear, kNeutral); // R -> N -> 1
    out = box.update(kDt, up(), at(0));
    CHECK_EQ(out.gear, 1);
}

TEST(reverse_goes_in_while_rolling_forwards) {
    Gearbox box;
    box.reset();
    auto slow = at(10.0f);
    slow.forward = 10.0f;
    CHECK_EQ(box.update(kDt, down(), slow).gear, kReverse);
}

TEST(reverse_goes_in_at_any_speed_in_a_slide) {
    Gearbox box;
    box.reset();
    auto sliding = at(20.0f);
    sliding.forward = 3.0f;
    CHECK_EQ(box.update(kDt, down(), sliding).gear, kReverse);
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
    CHECK_EQ(out.gear, 2);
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
    VehicleSnapshot v = at(12.0f);
    v.forward = 12.0f;
    CHECK_EQ(box.update(0.016f, down, v).event, Event::TooFastForReverse);
    CHECK_EQ(box.gear(), kNeutral);
    v.forward = -12.0f; // rolling backwards already
    CHECK_EQ(box.update(0.016f, down, v).event, Event::Shifted);
    CHECK_EQ(box.gear(), kReverse);
}

TEST(only_the_automatic_clutch_matches_the_revs) {
    GearboxConfig cfg;
    cfg.auto_clutch = true;
    Gearbox box(cfg);
    box.reset();
    CHECK(box.update(kDt, up(0.0f), at(30)).auto_shift);
    CHECK(run_for(box, 1.0f, {}, at(30)).auto_shift);        // still matched once the clutch is back in
    CHECK(box.update(kDt, clutch_in(), at(30)).auto_shift);  // the clutch button means nothing here
    Gearbox manual;
    manual.reset();
    CHECK(!manual.update(kDt, up(), at(30)).auto_shift);
    CHECK(!run_for(manual, 0.5f, {}, at(30)).auto_shift);
}

TEST(shift_just_after_letting_go_of_the_clutch_still_counts) {
    Gearbox box;
    box.reset();
    box.update(kDt, clutch_in(), at(10));
    box.update(0.05f, {}, at(10));
    CHECK_EQ(box.update(0.05f, up(0.0f), at(10)).event, Event::Shifted);
    CHECK_EQ(box.gear(), 1);
    run_for(box, 0.3f, {}, at(10));
    CHECK_EQ(refusal(box, up(0.0f), at(10)), Event::ShiftRefused);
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

namespace {

trans::GearboxConfig sequential() {
    trans::GearboxConfig c;
    c.auto_clutch = true;
    return c;
}

trans::VehicleSnapshot rolling(float speed, float wheel_rpm) {
    trans::VehicleSnapshot v;
    v.speed = v.forward = speed;
    v.wheel_rpm = wheel_rpm;
    return v;
}

} // namespace

TEST(sequential_waits_in_first_without_stalling_and_pulls_away_on_gas) {
    trans::Gearbox box(sequential());
    box.reset();
    trans::GearboxOutput out;
    for (int i = 0; i < 300; ++i) {
        out = box.update(1.0f / 60.0f, {}, rolling(0.0f, 0.0f));
        CHECK(out.event != trans::Event::Stalled);
    }
    CHECK_EQ(out.gear, 1);
    CHECK(out.engine_on);
    CHECK_NEAR(out.engagement, 0.0f, 1e-6f);
    trans::DriverInput gas;
    gas.throttle = 0.3f;
    out = box.update(1.0f / 60.0f, gas, rolling(0.0f, 0.0f));
    CHECK_NEAR(out.engagement, 1.0f, 1e-6f);
    CHECK(!out.auto_shift); // the clutch slips it away instead of the game snapping it shut
}

TEST(sequential_shifts_through_the_box_without_the_clutch) {
    trans::Gearbox box(sequential());
    box.reset();
    trans::DriverInput up, down;
    up.throttle = 1.0f;
    down.shift_down = true;
    box.update(1.0f / 60.0f, up, rolling(5.0f, 0.5f));
    up.shift_up = true;
    CHECK_EQ(box.update(1.0f / 60.0f, up, rolling(12.0f, 0.6f)).gear, 2);
    const auto out = box.update(1.0f / 60.0f, up, rolling(20.0f, 0.6f));
    CHECK_EQ(out.gear, 3);
    CHECK(out.auto_shift); // matched for the player
    for (int gear : {2, 1, 0}) CHECK_EQ(box.update(1.0f / 60.0f, down, rolling(5.0f, 0.3f)).gear, gear);
    CHECK_EQ(box.update(1.0f / 60.0f, down, rolling(0.0f, 0.0f)).gear, trans::kReverse);
}

TEST(sequential_brakes_to_a_stop_in_any_gear) {
    trans::Gearbox box(sequential());
    box.reset();
    trans::DriverInput up;
    up.shift_up = true;
    up.throttle = 1.0f;
    for (int i = 0; i < 3; ++i) box.update(1.0f / 60.0f, up, rolling(25.0f, 0.6f));
    for (int i = 0; i < 300; ++i) {
        const float left = 1.0f - static_cast<float>(i) / 300.0f;
        const auto out = box.update(1.0f / 60.0f, {}, rolling(25.0f * left, 0.6f * left));
        CHECK(out.engine_on);
        CHECK(out.event != trans::Event::Stalled);
    }
}

TEST(sequential_turned_on_at_speed_picks_a_fitting_gear) {
    trans::Gearbox box(sequential());
    box.reset();
    CHECK(box.update(1.0f / 60.0f, {}, rolling(30.0f, -1.0f)).gear >= 4);
}

TEST(sequential_restarts_an_engine_that_had_stalled) {
    trans::Gearbox box; // manual clutch
    box.reset(false);
    CHECK(!box.update(1.0f / 60.0f, {}, rolling(0.0f, 0.0f)).engine_on);
    box.set_config(sequential());
    const auto out = box.update(1.0f / 60.0f, {}, rolling(0.0f, 0.0f));
    CHECK(out.event == trans::Event::Started);
    CHECK(out.engine_on);
}

TEST(sequential_ignores_the_clutch_button) {
    trans::Gearbox box(sequential());
    box.reset();
    trans::DriverInput in;
    in.throttle = 1.0f;
    in.clutch_pedal = 1.0f;
    CHECK_NEAR(box.update(1.0f / 60.0f, in, rolling(10.0f, 0.5f)).engagement, 1.0f, 1e-6f);
}

namespace {
// Rolling at a speed that asks for 0.6 of the revs in third.
VehicleSnapshot rolling(float rpm) {
    VehicleSnapshot v = at(20);
    v.forward = 20;
    v.free_revs = true;
    v.game_rpm = rpm;
    v.game_top_gear = 5;
    const float asked[]{0.0f, 1.6f, 0.9f, 0.6f, 0.45f, 0.35f};
    for (int i = 0; i < 6; ++i) v.gear_rpm[i] = asked[i];
    return v;
}

GearboxConfig clutchless() { GearboxConfig c; c.clutchless_shifts = true; return c; }

Gearbox in_third(GearboxConfig config = clutchless()) {
    Gearbox box(config);
    box.reset();
    for (int i = 0; i < 3; ++i) box.update(kDt, up(), rolling(0.6f));
    for (int i = 0; i < 20; ++i) box.update(kDt, {}, rolling(0.6f)); // the clutch is long up
    return box;
}
} // namespace

TEST(clutchless_upshift_goes_in_when_the_revs_have_fallen) {
    auto box = in_third();
    auto out = box.update(kDt, up(0.0f), rolling(0.6f));
    CHECK_EQ(out.gear, kNeutral);
    CHECK_EQ(out.pending, 4);
    CHECK_NEAR(out.engagement, 0.0f, 1e-6f);
    CHECK_EQ(box.update(kDt, {}, rolling(0.56f)).gear, kNeutral);
    out = box.update(kDt, {}, rolling(0.52f));
    CHECK_EQ(out.event, Event::Shifted);
    CHECK_EQ(out.gear, 4);
    CHECK_EQ(out.pending, kNeutral);
    CHECK_NEAR(out.engagement, 1.0f, 1e-6f);
}

TEST(clutchless_downshift_needs_a_blip) {
    auto box = in_third();
    CHECK_EQ(box.update(kDt, down(0.0f), rolling(0.6f)).pending, 2);
    DriverInput gas;
    gas.throttle = 1.0f;
    CHECK_EQ(box.update(kDt, gas, rolling(0.75f)).gear, kNeutral);
    CHECK_EQ(box.update(kDt, gas, rolling(0.85f)).gear, 2);
}

TEST(missed_clutchless_shift_grinds_and_the_next_one_counts_from_the_old_gear) {
    for (const bool upwards : {true, false}) {
        auto box = in_third();
        box.update(kDt, down(0.0f), rolling(0.6f));
        int ground = 0;
        for (int i = 0; i < 90; ++i) ground += box.update(kDt, {}, rolling(0.3f)).event == Event::Ground;
        CHECK_EQ(ground, 1);
        CHECK_EQ(box.gear(), kNeutral);
        CHECK_EQ(box.update(kDt, upwards ? up() : down(), rolling(0.3f)).gear, upwards ? 4 : 2);
    }
}

TEST(pressing_the_clutch_helps_a_pending_gear_in) {
    auto box = in_third();
    box.update(kDt, down(0.0f), rolling(0.6f));
    CHECK_EQ(box.update(kDt, clutch_in(), rolling(0.6f)).gear, 2);
}

TEST(neutral_cancels_a_pending_gear) {
    auto box = in_third();
    box.update(kDt, down(0.0f), rolling(0.6f));
    DriverInput n;
    n.neutral = true;
    CHECK_EQ(box.update(kDt, n, rolling(0.6f)).pending, kNeutral);
    CHECK_EQ(box.update(kDt, {}, rolling(0.9f)).gear, kNeutral);
    CHECK_EQ(box.update(kDt, up(), rolling(0.9f)).gear, 1); // a real neutral again
}

TEST(clutchless_shifts_are_refused_when_they_cannot_work) {
    auto box = in_third();
    auto gas = up(0.0f);
    gas.throttle = 0.8f;
    CHECK_EQ(refusal(box, gas, rolling(0.6f)), Event::OnTheGas);
    CHECK_EQ(box.gear(), 3);
    auto fast = rolling(0.6f);
    fast.gear_rpm[2] = 1.05f;
    CHECK_EQ(box.update(kDt, down(0.0f), fast).event, Event::TooFastForGear);
    auto fixed = rolling(0.6f);
    fixed.free_revs = false; // the game works the revs
    CHECK_EQ(refusal(box, up(0.0f), fixed), Event::ShiftRefused);
    CHECK_EQ(box.gear(), 3);
    GearboxConfig off;
    off.clutchless_shifts = false;
    auto strict = in_third(off);
    CHECK_EQ(refusal(strict, up(0.0f), rolling(0.6f)), Event::ShiftRefused);

    Gearbox standing(clutchless());
    standing.reset();
    auto still = at(0);
    still.free_revs = true;
    still.game_rpm = 0.15f;
    CHECK_EQ(refusal(standing, up(0.0f), still), Event::ShiftRefused);
    CHECK_EQ(refusal(standing, down(0.0f), still), Event::ShiftRefused); // reverse
}

TEST(only_the_clutch_pedal_allows_a_money_shift) {
    GearboxConfig config;
    auto box = in_third(config);
    auto fast = rolling(0.9f);
    fast.gear_rpm[2] = 1.4f;
    CHECK_EQ(box.update(kDt, down(), fast).gear, 2);
    config.auto_clutch = true;
    Gearbox sequential(config);
    sequential.reset();
    for (int i = 0; i < 6; ++i) sequential.update(kDt, up(0.0f), rolling(0.6f));
    const int before = sequential.gear();
    fast.gear_rpm[before - 1] = 1.4f;
    const auto out = sequential.update(kDt, down(0.0f), fast);
    CHECK_EQ(out.event, Event::TooFastForGear);
    CHECK_EQ(out.gear, before);
}

TEST(gears_can_be_selected_directly) {
    auto box = in_third();
    DriverInput fifth = clutch_in();
    fifth.select = 5;
    CHECK_EQ(box.update(kDt, fifth, rolling(0.6f)).gear, 5);
    fifth.select = 6; // it has five
    CHECK_EQ(box.update(kDt, fifth, rolling(0.6f)).gear, 5);
    fifth.select = kReverse;
    CHECK_EQ(box.update(kDt, fifth, rolling(0.6f)).event, Event::TooFastForReverse);
    CHECK_EQ(box.gear(), 5);
    for (int i = 0; i < 20; ++i) box.update(kDt, {}, rolling(0.35f));
    DriverInput second; // without the clutch it waits for the revs
    second.select = 2;
    CHECK_EQ(box.update(kDt, second, rolling(0.35f)).pending, 2);
    CHECK_EQ(box.update(kDt, {}, rolling(0.9f)).gear, 2);
    CHECK_EQ(box.update(kDt, fifth, at(0.0f)).gear, kReverse);
}

TEST(automatic_clutch_refuses_a_money_shift_from_neutral_too) {
    GearboxConfig config;
    config.auto_clutch = true;
    Gearbox box(config);
    box.reset();
    DriverInput n;
    n.neutral = true;
    box.update(kDt, n, rolling(0.6f));
    CHECK_EQ(box.gear(), kNeutral);
    DriverInput first;
    first.select = 1;
    CHECK_EQ(box.update(kDt, first, rolling(0.6f)).event, Event::TooFastForGear);
    CHECK_EQ(box.gear(), kNeutral);
}

// A semi's revs take 1.9 s to fall: first to second must still go in without the clutch, in time.
TEST(clutchless_upshifts_work_with_a_trucks_slow_revs) {
    for (const float from : {1400.0f, 1800.0f, 2200.0f}) {
        auto box = in_third();
        float rpm = from, t = 0.0f;
        auto state = [&] {
            auto v = rolling(rpm / 2200.0f);
            v.gear_rpm[3] = from / 2200.0f;
            v.gear_rpm[4] = 0.69f * from / 2200.0f; // the ratios of first and second
            return v;
        };
        auto out = box.update(kDt, up(0.0f), state());
        for (; t < 3.0f && out.pending != kNeutral; t += kDt) {
            rpm += trans::free_rev_rate(rpm, 0.0f, 650.0f, 2200.0f, {0.75f, 1.9f}) * kDt;
            out = box.update(kDt, {}, state());
        }
        std::printf("    from %.0f rpm: in after %.2f s\n", from, t);
        CHECK_EQ(out.gear, 4);
    }
}

TEST(another_car_does_not_inherit_the_learned_top_speed) {
    Gearbox box;
    box.reset();
    VehicleSnapshot v;
    v.speed = 120.0f;
    box.update(0.016f, {}, v);
    CHECK_NEAR(box.learned_top_speed(), 120.0f, 1e-3f);
    box.reset();
    CHECK_NEAR(box.learned_top_speed(), box.config().top_speed, 1e-3f);
}

TEST(an_unknown_engine_does_not_stall) {
    for (const bool unknown : {false, true}) {
        Gearbox box;
        box.reset();
        VehicleSnapshot v;
        v.no_engine = unknown;
        DriverInput in;
        in.clutch_pedal = 1.0f;
        in.select = 1;
        CHECK(box.update(0.016f, in, v).gear == 1);
        in = {};
        bool running = true;
        for (int i = 0; i < 120; ++i) running = box.update(0.016f, in, v).engine_on;
        CHECK(running == unknown);
    }
}

namespace {
// Third gear in a car whose lever takes a while.
VehicleSnapshot slow_lever(float seconds, float rpm = 0.6f) {
    auto v = rolling(rpm);
    v.lever_time = seconds;
    return v;
}
GearboxConfig strict() { GearboxConfig c; c.lever_grind = true; return c; }
} // namespace

TEST(the_lever_takes_its_time_and_then_the_gear_is_in) {
    for (const float seconds : {0.05f, 0.18f, 0.3f}) {
        auto box = in_third(strict());
        auto out = box.update(kDt, up(), slow_lever(seconds));
        CHECK_EQ(out.event, Event::None);
        CHECK_EQ(out.gear, kNeutral);
        CHECK_EQ(out.pending, 4);
        CHECK(out.lever);
        float t = 0.0f;
        for (; t < 1.0f && out.event != Event::Shifted; t += kDt) out = box.update(kDt, clutch_in(), slow_lever(seconds));
        CHECK_EQ(out.gear, 4);
        CHECK(!out.lever);
        CHECK_NEAR(t, seconds, 1.5f * kDt);
    }
}

TEST(a_rushed_shift_grinds_only_where_it_is_meant_to) {
    for (const bool grinds : {true, false}) {
        auto box = in_third(grinds ? strict() : GearboxConfig{});
        box.update(kDt, up(), slow_lever(0.3f));
        int rushed = 0;
        for (int i = 0; i < 40; ++i) rushed += box.update(kDt, {}, slow_lever(0.3f)).event == Event::Rushed;
        CHECK_EQ(rushed, grinds ? 1 : 0);
        CHECK_EQ(box.gear(), grinds ? kNeutral : 4);
        if (!grinds) continue;
        CHECK_EQ(box.update(kDt, {}, slow_lever(0.3f)).pending, 4); // still waiting
        box.update(kDt, up(), slow_lever(0.3f)); // the same tap again means the same gear
        for (int i = 0; i < 40; ++i) box.update(kDt, clutch_in(), slow_lever(0.3f));
        CHECK_EQ(box.gear(), 4);
    }
}

TEST(a_quick_lever_forgives_a_late_shift) {
    auto box = in_third(strict());
    box.update(kDt, clutch_in(), slow_lever(0.05f));
    box.update(0.1f, {}, slow_lever(0.05f));
    box.update(kDt, up(0.0f), slow_lever(0.05f));
    for (int i = 0; i < 6; ++i) box.update(kDt, {}, slow_lever(0.05f));
    CHECK_EQ(box.gear(), 4);
}

TEST(quick_taps_count_on_from_the_gear_on_its_way) {
    auto box = in_third();
    box.update(kDt, up(), slow_lever(0.2f));
    CHECK_EQ(box.update(kDt, up(), slow_lever(0.2f)).pending, 5);
    CHECK_EQ(box.update(kDt, up(), slow_lever(0.2f)).pending, 5); // there is no sixth
    CHECK_EQ(box.update(kDt, down(), slow_lever(0.2f)).pending, 4);
    DriverInput n = clutch_in();
    n.neutral = true;
    CHECK_EQ(box.update(kDt, n, slow_lever(0.2f)).pending, kNeutral);

    Gearbox standing;
    standing.reset();
    auto still = at(0);
    still.lever_time = 0.2f;
    CHECK_EQ(standing.update(kDt, down(), still).pending, kReverse);
    CHECK_EQ(standing.update(kDt, down(), still).pending, kReverse); // one tap too many
    for (int i = 0; i < 20; ++i) standing.update(kDt, clutch_in(), still);
    CHECK_EQ(standing.gear(), kReverse);
}

TEST(clutchless_shifts_wait_for_the_lever_too) {
    auto box = in_third();
    box.update(kDt, up(0.0f), slow_lever(0.2f));
    CHECK_EQ(box.update(kDt, {}, slow_lever(0.2f, 0.45f)).gear, kNeutral); // the revs fit, the lever is not there
    for (int i = 0; i < 7; ++i) box.update(kDt, {}, slow_lever(0.2f, 0.45f));
    CHECK_EQ(box.gear(), 4);
}

TEST(the_automatic_clutch_stays_open_until_the_lever_is_home) {
    GearboxConfig config = strict();
    config.auto_clutch = true;
    Gearbox box(config);
    box.reset();
    DriverInput gas;
    gas.throttle = 1.0f;
    for (int i = 0; i < 60; ++i) box.update(kDt, gas, slow_lever(0.3f));
    const int before = box.gear();
    box.update(kDt, up(0.0f), slow_lever(0.3f));
    for (int i = 0; i < 16; ++i) {
        const auto out = box.update(kDt, gas, slow_lever(0.3f));
        CHECK_NEAR(out.engagement, 0.0f, 1e-6f);
        CHECK(out.event != Event::Rushed);
    }
    for (int i = 0; i < 40; ++i) box.update(kDt, gas, slow_lever(0.3f));
    CHECK_EQ(box.gear(), before + 1);
    CHECK_NEAR(box.update(kDt, gas, slow_lever(0.3f)).engagement, 1.0f, 1e-6f);
}

TEST(a_box_with_fewer_gears_does_not_stay_in_one_it_lacks) {
    auto box = in_third();
    auto fewer = rolling(0.6f);
    fewer.game_top_gear = 2;
    CHECK_EQ(box.update(kDt, {}, fewer).gear, 2);
}

// How Ethan shifts, from 468 recorded shifts: the clutch button is let go 0.14 s after the shift, one time in ten after 0.035 s, one in twenty
// after 0.022 s. With slower levers a third of the shifts ground, which was no fun at all.
TEST(an_ordinary_quick_shift_never_grinds_in_any_car) {
    for (int k = 0; k < kKinds; ++k)
        for (const float dt : {1.0f / 45.0f, 1.0f / 60.0f, 1.0f / 140.0f})
            for (const float button : {0.1f, 0.15f}) // clutch_button_time
                for (const float hold : {0.022f, 0.035f, 0.14f}) {
                    auto box = in_third(strict());
                    const auto car = slow_lever(character(static_cast<Kind>(k)).lever);
                    box.update(dt, up(), car);
                    for (float t = dt; t < 0.5f; t += dt) {
                        DriverInput in;
                        in.clutch_pedal = t < hold ? 1.0f : std::max(0.0f, 1.0f - (t - hold) / button);
                        CHECK(box.update(dt, in, car).event != Event::Rushed);
                    }
                    CHECK_EQ(box.gear(), 4);
                }
}

namespace {
// Third to fourth with the clutch let go at once in a slow car: the gear has not gone in.
Gearbox rushed_shift() {
    auto box = in_third(strict());
    box.update(kDt, up(), slow_lever(0.3f));
    int rushed = 0;
    for (int i = 0; i < 60; ++i) rushed += box.update(kDt, {}, slow_lever(0.3f)).event == Event::Rushed;
    CHECK_EQ(rushed, 1);
    CHECK_EQ(box.gear(), kNeutral);
    return box;
}
} // namespace

TEST(a_rushed_gear_slips_in_once_the_revs_match) {
    const float wanted = slow_lever(0.3f).gear_rpm[4];
    for (const float step : {0.01f, 0.13f}) { // also when a frame jumps right over the match
        auto box = rushed_shift();
        for (int i = 0; i < 300; ++i) CHECK_EQ(box.update(kDt, {}, slow_lever(0.3f, wanted + 0.17f)).event, Event::None); // however long it takes
        CHECK_EQ(box.gear(), kNeutral);
        int shifted = 0;
        for (float rpm = wanted + 0.17f; rpm > wanted - 0.1f && !shifted; rpm -= step)
            shifted += box.update(kDt, {}, slow_lever(0.3f, rpm)).event == Event::Shifted;
        CHECK_EQ(shifted, 1);
        CHECK_EQ(box.gear(), 4);
    }
    auto blipped = rushed_shift(); // from below, with gas
    DriverInput gas;
    gas.throttle = 1.0f;
    for (float rpm = wanted - 0.2f; rpm < wanted + 0.1f; rpm += 0.01f) blipped.update(kDt, gas, slow_lever(0.3f, rpm));
    CHECK_EQ(blipped.gear(), 4);
}

TEST(a_rushed_gear_goes_in_with_the_clutch_or_is_given_up) {
    auto clutch = rushed_shift();
    CHECK_EQ(clutch.update(kDt, clutch_in(), slow_lever(0.3f)).gear, 4);

    auto neutral = rushed_shift();
    DriverInput n;
    n.neutral = true;
    CHECK_EQ(neutral.update(kDt, n, slow_lever(0.3f)).pending, kNeutral);

    auto back = rushed_shift();
    CHECK_EQ(back.update(kDt, down(), slow_lever(0.3f)).pending, 3); // the gear it came from
}

TEST(a_rushed_reverse_waits_for_the_clutch_and_a_slow_car) {
    for (const float forward : {0.0f, 3.0f, 20.0f}) { // standing, sliding sideways, driving on
        Gearbox box(strict());
        box.reset();
        auto car = at(0);
        car.lever_time = 0.3f;
        box.update(kDt, down(), car);
        for (int i = 0; i < 60; ++i) box.update(kDt, {}, car);
        CHECK_EQ(box.gear(), kNeutral);
        if (forward > 0.0f) {
            car.speed = 20.0f;
            car.forward = forward;
            box.update(kDt, {}, car);
        }
        for (int i = 0; i < 5; ++i) box.update(kDt, clutch_in(), car);
        CHECK_EQ(box.gear(), forward > 11.0f ? kNeutral : kReverse);
    }
}

// Its idle is 850 of 8500 rpm, below stall_rpm: rolling just above idle it stalled.
TEST(a_simulated_engine_decides_alone_when_it_stalls) {
    Gearbox box;
    box.reset();
    box.update(kDt, up(), at(2));
    VehicleSnapshot vehicle = at(2);
    vehicle.game_rpm = vehicle.wheel_rpm = 1000.0f / 8500.0f;
    vehicle.engine_simulated = true;
    run_for(box, 3.0f, {}, vehicle);
    CHECK(!box.stalled());
    vehicle.engine_died = true;
    CHECK_EQ(box.update(kDt, {}, vehicle).event, Event::Stalled);
}

namespace {
// In this gear at 15 m/s, the clutch out.
Gearbox driving_in(int gear, GearboxConfig config = {}) {
    Gearbox box(config);
    box.reset();
    DriverInput pick = clutch_in();
    pick.select = gear;
    box.update(kDt, pick, at(15));
    run_for(box, 0.5f, {}, at(15));
    return box;
}
} // namespace

TEST(nearly_standing_one_shift_down_goes_straight_to_first) {
    auto box = driving_in(5);
    CHECK_EQ(run_for(box, 2.0f, clutch_in(), at(0)).gear, 5); // never by itself
    const auto out = box.update(kDt, down(), at(0));
    CHECK_EQ(out.event, Event::Shifted);
    CHECK_EQ(out.gear, 1);
    auto rolling_slowly = driving_in(4);
    CHECK_EQ(rolling_slowly.update(kDt, down(), at(3)).gear, 1);
    auto fast = driving_in(5);
    CHECK_EQ(fast.update(kDt, down(), at(6)).gear, 4);
}

TEST(one_quick_tap_after_going_straight_to_first_is_left_out) {
    for (const float lever : {0.0f, 0.12f}) {
        auto still = at(0);
        still.lever_time = lever;
        const auto tap = [&](Gearbox& box, float wait) {
            box.update(kDt, down(), still);
            return run_for(box, wait, clutch_in(), still).gear;
        };
        auto quick = driving_in(6);
        CHECK_EQ(tap(quick, 0.2f), 1);
        CHECK_EQ(tap(quick, 0.2f), 1); // left out
        CHECK_EQ(tap(quick, 0.2f), kNeutral);
        CHECK_EQ(tap(quick, 0.2f), kReverse);
        auto slow = driving_in(6);
        CHECK_EQ(tap(slow, 0.5f), 1);
        CHECK_EQ(tap(slow, 0.2f), kNeutral); // meant
    }
}

TEST(the_extra_tap_counts_when_it_is_not_to_be_ignored) {
    GearboxConfig config;
    config.ignore_extra_tap = false;
    auto box = driving_in(5, config);
    CHECK_EQ(box.update(kDt, down(), at(0)).gear, 1);
    CHECK_EQ(box.update(kDt, down(), at(0)).gear, kNeutral);
}

TEST(other_shifts_work_at_once_after_going_straight_to_first) {
    auto box = driving_in(5);
    box.update(kDt, down(), at(0));
    CHECK_EQ(box.update(kDt, up(), at(0)).gear, 2);
    CHECK_EQ(box.update(kDt, down(), at(0)).gear, 1); // one gear: nothing was skipped
    CHECK_EQ(box.update(kDt, down(), at(0)).gear, kNeutral);
    auto other = driving_in(5);
    other.update(kDt, down(), at(0));
    DriverInput neutral = clutch_in();
    neutral.neutral = true;
    CHECK_EQ(other.update(kDt, neutral, at(0)).gear, kNeutral);
}

TEST(straight_to_first_after_a_stall_needs_the_clutch) {
    auto box = driving_in(5);
    CHECK_EQ(run_for(box, 2.0f, {}, at(0)).event, Event::Stalled);
    CHECK_EQ(refusal(box, down(0.0f), at(0)), Event::ShiftRefused);
    CHECK_EQ(box.gear(), 5);
    CHECK_EQ(box.update(kDt, down(), at(0)).gear, 1);
}

TEST(straight_to_first_with_the_automatic_clutch) {
    GearboxConfig config;
    config.auto_clutch = true;
    auto box = driving_in(4, config);
    CHECK_EQ(run_for(box, 1.0f, {}, at(0)).gear, 4);
    CHECK_EQ(box.update(kDt, down(0.0f), at(0)).gear, 1);
}

TEST(straight_to_first_takes_the_levers_time) {
    auto box = driving_in(5);
    auto slow = at(1);
    slow.lever_time = 0.1f;
    const auto out = box.update(kDt, down(), slow);
    CHECK_EQ(out.gear, kNeutral);
    CHECK_EQ(out.pending, 1);
    CHECK_EQ(run_for(box, 0.15f, clutch_in(), slow).gear, 1);
}

TEST(without_straight_to_first_the_gears_go_down_one_by_one) {
    GearboxConfig off;
    off.straight_to_first = false;
    auto box = driving_in(5, off);
    CHECK_EQ(box.update(kDt, down(), at(0)).gear, 4);
}

namespace {
// Shifts and presses the clutch `ahead` seconds later. Counts the events that tell of a refusal.
int shift_ahead(Gearbox& box, DriverInput input, const VehicleSnapshot& vehicle, float dt, float ahead, float until = 0.6f) {
    int refused = 0;
    for (float t = 0.0f; t < until; t += dt) {
        input.clutch_pedal = t >= ahead ? 1.0f : 0.0f;
        const auto event = box.update(dt, input, vehicle).event;
        refused += event == Event::ShiftRefused || event == Event::OnTheGas;
        input.shift_up = input.shift_down = input.neutral = false;
    }
    return refused;
}
} // namespace

TEST(a_shift_just_before_the_clutch_counts_once) {
    for (const float dt : {1.0f / 45.0f, 1.0f / 60.0f, 1.0f / 140.0f})
        for (const float ahead : {0.01f, 0.022f})
            for (const float lever : {0.0f, 0.12f})
                for (const float throttle : {0.0f, 1.0f}) // with gas on Hardcore it would not even come out of gear
                    for (const auto& config : {GearboxConfig{}, clutchless()}) {
                        for (const bool upwards : {true, false}) {
                            auto box = in_third(config);
                            auto input = upwards ? up() : down();
                            input.throttle = throttle;
                            CHECK_EQ(shift_ahead(box, input, slow_lever(lever), dt, ahead), 0);
                            CHECK_EQ(box.gear(), upwards ? 4 : 2);
                        }
                    }
}

TEST(a_shift_long_before_the_clutch_is_refused_once) {
    for (const float dt : {1.0f / 45.0f, 1.0f / 60.0f, 1.0f / 140.0f})
        for (const float ahead : {0.05f, 0.1f, 0.2f, 9.0f}) {
            auto box = in_third(GearboxConfig{});
            CHECK_EQ(shift_ahead(box, up(), rolling(0.6f), dt, ahead), 1);
            CHECK_EQ(box.gear(), 3);
        }
}

// Off the gas on Hardcore the gear is out already, and waits for the revs.
TEST(a_late_clutch_does_not_save_a_shift_without_it) {
    for (const float dt : {1.0f / 45.0f, 1.0f / 60.0f, 1.0f / 140.0f})
        for (const float ahead : {0.05f, 0.1f, 0.3f})
            for (const float lever : {0.0f, 0.12f})
                for (const bool upwards : {true, false}) {
                    auto box = in_third();
                    CHECK_EQ(shift_ahead(box, upwards ? up() : down(), slow_lever(lever), dt, ahead), 1);
                    CHECK_EQ(box.gear(), kNeutral);
                    CHECK_EQ(shift_ahead(box, upwards ? up() : down(), slow_lever(lever), dt, 0.0f), 0); // counts from the old gear
                    CHECK_EQ(box.gear(), upwards ? 4 : 2);
                }
}

TEST(something_else_replaces_a_shift_kept_for_the_clutch) {
    auto neutral = in_third(GearboxConfig{});
    neutral.update(kDt, up(0.0f), rolling(0.6f));
    DriverInput n;
    n.neutral = true;
    CHECK_EQ(shift_ahead(neutral, n, rolling(0.6f), kDt, 0.02f), 0);
    CHECK_EQ(neutral.gear(), kNeutral);

    auto other = in_third(GearboxConfig{});
    other.update(kDt, up(0.0f), rolling(0.6f));
    CHECK_EQ(shift_ahead(other, down(), rolling(0.6f), kDt, 0.02f), 0);
    CHECK_EQ(other.gear(), 2);

    auto left = in_third(GearboxConfig{});
    left.update(kDt, up(0.0f), rolling(0.6f));
    left.reset();
    CHECK_EQ(shift_ahead(left, {}, at(0), kDt, 0.02f), 0);
    CHECK_EQ(left.gear(), kNeutral);

    auto automatic = in_third(GearboxConfig{});
    automatic.update(kDt, up(0.0f), rolling(0.6f));
    GearboxConfig config;
    config.auto_clutch = true;
    automatic.set_config(config);
    CHECK_EQ(shift_ahead(automatic, {}, rolling(0.6f), kDt, 0.02f), 0);
    CHECK_EQ(automatic.gear(), 3);
}

namespace {
Gearbox in_reverse(GearboxConfig config) {
    Gearbox box(config);
    box.reset();
    if (config.auto_clutch) box.update(kDt, {}, at(0)); // waits in first
    while (box.gear() != kReverse) box.update(kDt, down(), at(0));
    return box;
}
// Stalled in this gear, with the clutch out.
Gearbox stalled_in(int gear, GearboxConfig config = {}) {
    Gearbox box(config);
    box.reset();
    while (box.gear() != gear) box.update(kDt, up(), at(0));
    run_for(box, 2.0f, {}, at(0));
    CHECK(box.stalled());
    return box;
}
DriverInput gas(float pedal, float throttle = 0.6f) { DriverInput i; i.clutch_pedal = pedal; i.throttle = throttle; return i; }
} // namespace

TEST(shifting_up_from_reverse_skips_neutral_only_when_asked_to) {
    GearboxConfig config;
    auto box = in_reverse(config);
    CHECK_EQ(box.update(kDt, up(), at(0)).gear, kNeutral); // the default
    config.reverse_to_first = true;
    box = in_reverse(config);
    CHECK_EQ(box.update(kDt, up(), at(0)).gear, 1);
    CHECK_EQ(box.update(kDt, down(), at(0)).gear, kNeutral); // down goes through it as ever
    CHECK_EQ(box.update(kDt, down(), at(0)).gear, kReverse);
    run_for(box, 0.3f, {}, at(0));
    CHECK_EQ(box.update(kDt, up(0.0f), at(0)).gear, kNeutral); // without the clutch it only comes out
    config.auto_clutch = true;
    box = in_reverse(config);
    run_for(box, 0.5f, {}, at(0));
    CHECK_EQ(box.update(kDt, up(0.0f), at(0)).gear, 1);
}

TEST(reverse_to_first_works_with_a_slow_lever) {
    GearboxConfig config;
    config.reverse_to_first = true;
    auto box = in_reverse(config);
    auto truck = at(0);
    truck.lever_time = 0.12f;
    CHECK_EQ(box.update(kDt, up(), truck).pending, 1);
    CHECK_EQ(run_for(box, 0.2f, clutch_in(), truck).gear, 1);
}

TEST(a_stalled_engine_starts_in_any_gear_with_the_clutch_in) {
    for (const int gear : {1, 2, 3}) {
        auto box = stalled_in(gear);
        auto start = clutch_in();
        start.engine_start = true;
        const auto out = box.update(kDt, start, at(0));
        CHECK_EQ(out.event, Event::Started);
        CHECK_EQ(out.gear, gear);
    }
}

TEST(gas_starts_a_stalled_engine_with_the_clutch_in_or_in_neutral) {
    for (const int gear : {1, 2}) {
        auto box = stalled_in(gear);
        for (int i = 0; i < 30; ++i) CHECK_EQ(box.update(kDt, gas(0.0f), at(0)).event, Event::None); // the clutch is out
        const auto out = box.update(kDt, gas(1.0f), at(0)); // it may be pressed after the gas
        CHECK_EQ(out.event, Event::Started);
        CHECK_EQ(out.gear, gear);
    }
    Gearbox box;
    box.reset(false);
    CHECK_EQ(box.update(kDt, gas(0.0f, 0.1f), at(0)).event, Event::None); // too little
    CHECK_EQ(box.update(kDt, gas(0.0f), at(0)).event, Event::Started);
}

TEST(one_press_of_the_gas_starts_the_engine_once) {
    Gearbox box;
    box.reset(false);
    CHECK_EQ(box.update(kDt, gas(0.0f), at(0)).event, Event::Started);
    box.set_running(false); // it did not catch
    for (int i = 0; i < 30; ++i) CHECK_EQ(box.update(kDt, gas(0.0f), at(0)).event, Event::None);
    box.update(kDt, {}, at(0));
    CHECK_EQ(box.update(kDt, gas(0.0f), at(0)).event, Event::Started);
}

TEST(gas_held_through_a_stall_starts_the_engine_again_with_the_clutch) {
    Gearbox box;
    box.reset(false);
    box.update(kDt, gas(1.0f), at(0));
    box.update(kDt, up(), at(0));
    box.update(kDt, gas(1.0f), at(0));
    auto died = at(0);
    died.engine_simulated = died.engine_died = true;
    CHECK_EQ(box.update(kDt, gas(0.0f), died).event, Event::Stalled);
    CHECK_EQ(box.update(kDt, gas(0.0f), at(0)).event, Event::None); // only just let go: not in any more
    CHECK_EQ(box.update(kDt, gas(1.0f), at(0)).event, Event::Started);
}

TEST(gas_starts_nothing_when_that_is_off) {
    GearboxConfig config;
    config.start_with_gas = false;
    auto box = stalled_in(1, config);
    for (int i = 0; i < 30; ++i) CHECK_EQ(box.update(kDt, gas(1.0f), at(0)).event, Event::None);
    CHECK(box.stalled());
}
