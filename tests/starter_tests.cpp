#include "trans/gearbox.hpp"
#include "test.hpp"

#include "trans/launch.hpp"
#include "trans/starter.hpp"

#include <limits>

using trans::Starter;

TEST(starter_cranks_until_the_engine_idles) {
    Starter s;
    CHECK(s.update(0.0f, 650.0f, 0.1f) == Starter::Result::None);
    s.begin();
    for (int i = 0; i < 8; ++i) CHECK(s.update(0.0f, 650.0f, 0.1f) == Starter::Result::None);
    CHECK(s.cranking());
    CHECK(s.update(650.0f, 650.0f, 0.1f) == Starter::Result::Running);
    CHECK(!s.cranking());
}

TEST(starter_asks_again_and_gives_up_in_the_end) {
    Starter s;
    s.begin();
    int again = 0, instantly = 0, gave_up = 0;
    for (int i = 0; i < 100; ++i) {
        const auto result = s.update(0.0f, 650.0f, 0.1f);
        again += result == Starter::Result::Again;
        instantly += result == Starter::Result::Instantly;
        CHECK(gave_up == 0 || result == Starter::Result::None);
        gave_up += result == Starter::Result::GaveUp;
    }
    CHECK_EQ(again, 3);
    CHECK_EQ(instantly, 1);
    CHECK_EQ(gave_up, 1);
    CHECK(!s.cranking());
    s.begin(); // and starts afresh
    CHECK(s.cranking() && s.time() < 0.01f);
}

TEST(an_engine_found_off_can_be_started) {
    trans::EngineWatch watch;
    trans::Gearbox box;
    box.reset(true);
    for (int i = 0; i < 50; ++i) watch.update(0.0f, 1000.0f, true, false, 0.016f);
    CHECK(watch.stopped() && !watch.off()); // the game may still start it
    for (int i = 0; i < 20; ++i) watch.update(0.0f, 1000.0f, true, false, 0.016f);
    CHECK(watch.off());
    trans::DriverInput start;
    start.engine_start = true;
    CHECK(box.update(0.016f, start, {}).event != trans::Event::Started); // it believed the engine ran
    box.set_running(false);
    CHECK(!box.update(0.016f, {}, {}).engine_on);
    CHECK(box.update(0.016f, start, {}).event == trans::Event::Started);
}

TEST(a_running_starting_or_unknown_engine_is_not_off) {
    trans::EngineWatch watch;
    for (int i = 0; i < 100; ++i) {
        watch.update(300.0f, 1000.0f, true, false, 0.1f); // struggling
        CHECK(!watch.off());
        watch.update(0.0f, 1000.0f, true, true, 0.1f);    // the starter turns
        CHECK(!watch.off());
        watch.update(0.0f, 0.0f, true, false, 0.1f);
        CHECK(!watch.off());
    }
    watch.update(1000.0f, 1000.0f, false, false, 0.1f);
    CHECK(watch.running());
    watch.give_up();
    for (int i = 0; i < 100; ++i) watch.update(0.0f, 1000.0f, true, false, 0.1f);
    CHECK(watch.stopped() && !watch.off() && !watch.waiting()); // only the player tries again
}

TEST(without_stalling_an_engine_that_is_off_starts_by_itself) {
    trans::GearboxConfig config;
    config.stalling = false;
    trans::Gearbox box(config);
    box.set_running(false);
    CHECK(box.update(0.016f, {}, {}).event == trans::Event::Started);
}

TEST(the_game_has_time_to_start_the_engine_while_the_player_gets_in) {
    trans::EngineWatch watch;
    watch.enter(true);
    for (int i = 0; i < 31; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(!watch.off() && watch.waiting() && watch.starting());
    watch.update(400.0f, 800.0f, true, false, 0.1f); // it turns: nothing to stall yet
    CHECK(watch.starting());
    watch.update(800.0f, 800.0f, true, false, 0.1f);
    CHECK(watch.running() && !watch.starting());
    watch.update(400.0f, 800.0f, true, false, 0.1f); // from now on it can stall
    CHECK(!watch.starting());
    for (int i = 0; i < 12; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(watch.off()); // and is soon known to be off
}

TEST(an_engine_the_game_leaves_off_is_off_in_the_end) {
    trans::EngineWatch watch;
    watch.enter(true);
    for (int i = 0; i < 37; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(watch.off() && !watch.starting());
    watch.update(300.0f, 800.0f, false, false, 0.1f); // started late after all: the car must stay awake for it
    CHECK(watch.turning() && !watch.starting());
    watch.enter(false); // nobody may start it
    for (int i = 0; i < 12; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(watch.off());
}

TEST(a_parked_car_starts_once_the_player_sits) {
    trans::EngineWatch watch;
    watch.enter(true);
    for (int i = 0; i < 80; ++i) { // a long climb in
        watch.update(0.0f, 800.0f, true, false, 0.1f, false);
        CHECK(!watch.wants_start() && !watch.off() && watch.starting());
    }
    for (int i = 0; i < 4; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(!watch.wants_start()); // the game may do it
    for (int i = 0; i < 2; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(watch.wants_start() && !watch.off());
    watch.update(0.0f, 800.0f, true, true, 0.1f); // the starter turns
    CHECK(!watch.wants_start());
    watch.give_up();
    for (int i = 0; i < 20; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(!watch.wants_start());
}

TEST(a_car_the_mod_may_not_start_or_that_has_run_is_not_started) {
    trans::EngineWatch watch;
    watch.enter(false);
    for (int i = 0; i < 20; ++i) {
        watch.update(0.0f, 800.0f, true, false, 0.1f);
        CHECK(!watch.wants_start());
    }
    CHECK(watch.off());
    watch.enter(true);
    watch.update(800.0f, 800.0f, true, false, 0.1f);
    for (int i = 0; i < 20; ++i) { // the game switches it off while the player climbs out
        watch.update(0.0f, 800.0f, true, false, 0.1f, false);
        CHECK(!watch.wants_start() && !watch.off());
    }
}

TEST(after_a_hotwiring_only_the_game_starts_the_engine) {
    trans::EngineWatch watch;
    watch.enter(false, true);
    for (int i = 0; i < 34; ++i) {
        watch.update(0.0f, 800.0f, true, false, 0.1f);
        CHECK(!watch.wants_start() && !watch.off() && watch.starting());
    }
    for (int i = 0; i < 3; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(watch.off() && !watch.wants_start()); // then the player may
}

namespace {
constexpr float kTick = 0.01f;
// The clutch is out while the starter turns.
trans::StartClutch::Input let_out(bool starting, float rpm) { return {starting, true, 0.0f, rpm, 800.0f, 0.15f, 0.15f}; }
}

TEST(a_clutch_let_out_early_waits_for_the_engine_and_comes_in_gently) {
    trans::StartClutch clutch;
    CHECK(clutch.update(let_out(false, 800.0f), kTick) == 1.0f); // no start: not its business
    for (int i = 0; i < 60; ++i) CHECK(clutch.update(let_out(true, 0.0f), kTick) == 0.0f);
    CHECK(clutch.update(let_out(false, 650.0f), kTick) == 0.0f); // it runs, but does not idle yet
    CHECK(clutch.active());
    float before = clutch.update(let_out(false, 780.0f), kTick);
    CHECK(before >= 0.15f && before < 0.3f); // from the bite
    int ticks = 1;
    while (clutch.active() && ticks < 100) {
        const float now = clutch.update(let_out(false, 700.0f), kTick); // the engine labours: it goes on closing
        CHECK(now > before);
        before = now;
        ++ticks;
    }
    CHECK(ticks >= 11 && ticks <= 15);
    CHECK(clutch.update(let_out(false, 700.0f), kTick) == 1.0f);
}

TEST(the_start_clutch_never_stays_open) {
    for (const float rpm : {650.0f, std::numeric_limits<float>::quiet_NaN()}) {
        trans::StartClutch clutch;
        clutch.update(let_out(true, 0.0f), kTick);
        for (int i = 0; i < 70; ++i) clutch.update(let_out(false, rpm), kTick);
        CHECK(!clutch.active());
    }
    trans::StartClutch clutch;
    clutch.update(let_out(true, 0.0f), kTick);
    auto in = let_out(false, 800.0f);
    in.release_time = 0.0f;
    CHECK(clutch.update(in, kTick) == 1.0f);
}

TEST(a_pressed_clutch_or_a_rolling_car_ends_the_start_clutch) {
    trans::StartClutch clutch;
    clutch.update(let_out(true, 0.0f), kTick);
    auto in = let_out(false, 650.0f);
    in.pedal = 1.0f;
    CHECK(clutch.update(in, kTick) == 1.0f && !clutch.active());
    CHECK(clutch.update(let_out(false, 650.0f), kTick) == 1.0f); // the pedal alone decides from now on
    in = let_out(true, 0.0f);
    in.standing = false;
    CHECK(clutch.update(in, kTick) == 1.0f && !clutch.active());
}

// First gear picked and the clutch let out while the starter turns, without Launch Assist.
TEST(a_clutch_let_out_early_pulls_away_with_gas_and_stalls_without) {
    for (const float gas : {0.0f, 0.4f}) {
        trans::StartClutch clutch;
        trans::LaunchEngine launch;
        trans::LaunchConfig config;
        config.assist = false;
        float speed = 0.0f, rpm = 640.0f; // m/s, and an engine that has just caught
        bool died = false, met = false;
        constexpr float dt = 1.0f / 140.0f, ratio = 11.23f, radius = 0.33f, peak = 386.0f;
        clutch.update(let_out(true, 0.0f), dt);
        for (float t = 0.0f; t < 6.0f && !died && !met; t += dt) {
            const float wheels = speed / radius * ratio * 9.5493f;
            auto in = let_out(false, rpm);
            in.standing = speed < 0.5f;
            const float torque = -10.5f + gas * (0.7f * peak + 10.5f);
            const auto out = launch.update({clutch.update(in, dt), gas, rpm, wheels, 800.0f, 5200.0f, torque, peak, dt, false}, config);
            died = out.died;
            met = out.met;
            if (out.active) {
                rpm = std::max(out.rpm, 800.0f);
                speed += out.engagement * 0.85f * peak * (rpm > wheels ? 1.0f : -1.0f) * ratio / radius / 1500.0f * dt;
            } else {
                rpm = std::min(rpm + 1500.0f * dt, 800.0f); // it comes up to idle
            }
        }
        CHECK(died == (gas == 0.0f));
        CHECK(met == (gas > 0.0f));
    }
}
