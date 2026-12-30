#include "test.hpp"

#include "game/control_gate.hpp"

using game_state::ControlGate;
using game_state::Signals;

namespace {
constexpr float kFrame = 0.01f;

Signals at_scale(float scale) { Signals s; s.frame_time = kFrame * scale; return s; }
bool run(ControlGate& gate, const Signals& s, float seconds) {
    for (float t = 0.0f; t < seconds; t += kFrame) gate.update(s, kFrame);
    return gate.taken();
}
ControlGate driving() {
    ControlGate gate;
    run(gate, at_scale(1.0f), 1.0f);
    return gate;
}
}

TEST(a_mod_shop_is_the_games_until_the_car_is_let_go) {
    auto gate = driving();
    auto shop = at_scale(1.0f);
    shop.interior = true;
    shop.gameplay_cam = false; // driving in
    CHECK(run(gate, shop, 1.0f));
    shop.gameplay_cam = shop.car_held = true; // its menu
    CHECK(run(gate, shop, 5.0f));
    CHECK(run(gate, at_scale(1.0f), 0.1f));
    CHECK(gate.update(shop, kFrame)); // the wait starts over
    CHECK(run(gate, at_scale(1.0f), 0.1f));
    CHECK(!run(gate, at_scale(1.0f), 0.1f));
    CHECK(gate.after_scene());
}

TEST(a_car_held_on_a_slope_or_in_a_garage_is_the_players) {
    auto gate = driving();
    auto slope = at_scale(1.0f);
    slope.car_held = true;
    CHECK(!run(gate, slope, 5.0f));
    slope.interior = true; // getting in or out
    CHECK(!run(gate, slope, 5.0f));
}

TEST(a_pay_n_spray_is_the_games_from_rolling_in) {
    auto gate = driving();
    auto shop = at_scale(1.0f);
    shop.interior = shop.game_brakes = true; // recorded: no throttle whatever is pressed, brake 0.0045, then 1
    CHECK(run(gate, shop, 0.7f));
    shop.braking = true; // pressed in the shop
    CHECK(run(gate, shop, 5.0f));
    CHECK(run(gate, at_scale(1.0f), 0.1f));
    CHECK(!run(gate, at_scale(1.0f), 0.1f));
    CHECK(gate.after_scene());
}

TEST(the_brake_at_a_garage_door_is_nothing) {
    auto gate = driving();
    auto door = at_scale(1.0f);
    door.interior = door.game_brakes = true; // recorded: 0.33 s
    for (int i = 0; i < 4; ++i) {
        CHECK(!run(gate, door, 0.4f));
        CHECK(!run(gate, at_scale(1.0f), 0.05f));
    }
}

TEST(braking_outside_or_with_the_players_own_pedal_is_the_players) {
    auto gate = driving();
    auto s = at_scale(1.0f);
    s.game_brakes = true;
    CHECK(!run(gate, s, 5.0f));
    s.interior = s.braking = true; // a parking garage
    CHECK(!run(gate, s, 5.0f));
}

TEST(a_scripted_camera_is_the_games_at_once) {
    auto gate = driving();
    auto scene = at_scale(1.0f);
    scene.gameplay_cam = false;
    CHECK(gate.update(scene, kFrame));
    // Into the shop's menu: the ordinary camera is back a little before the car is held.
    CHECK(run(gate, at_scale(1.0f), 0.07f));
    auto shop = at_scale(1.0f);
    shop.interior = shop.car_held = true;
    CHECK(gate.update(shop, kFrame));
    CHECK(run(gate, shop, 1.0f));
    CHECK(!run(gate, at_scale(1.0f), 1.0f));
}

TEST(a_camera_that_was_never_ordinary_is_not_believed) {
    ControlGate gate;
    auto s = at_scale(1.0f);
    s.gameplay_cam = false;
    CHECK(!run(gate, s, 5.0f));
}

TEST(a_slow_shot_of_a_crash_is_the_games) {
    auto gate = driving();
    auto crash = at_scale(0.25f);
    crash.cinematic_cam = true;
    crash.gameplay_cam = false;
    CHECK(run(gate, crash, 0.2f));
    CHECK(run(gate, crash, 2.0f));
    CHECK_NEAR(gate.time_scale(), 0.25f, 0.01f);
    CHECK_NEAR(gate.slowest(), 0.25f, 0.01f);
    CHECK(!run(gate, at_scale(1.0f), 1.0f));
    CHECK_NEAR(gate.time_scale(), 1.0f, 1e-6f);
    CHECK(!gate.after_scene()); // it goes on in its gear
}

TEST(the_player_drives_on_in_the_cinematic_view_and_in_slow_time) {
    auto gate = driving();
    auto view = at_scale(1.0f);
    view.cinematic_cam = true;
    view.gameplay_cam = false;
    CHECK(!run(gate, view, 2.0f));
    CHECK(!run(gate, at_scale(0.3f), 2.0f)); // the weapon wheel
    CHECK(gate.slow());
    CHECK_NEAR(gate.time_scale(), 0.3f, 0.01f);
}

TEST(a_hitch_is_not_slow_motion) {
    auto gate = driving();
    auto view = at_scale(1.0f);
    view.cinematic_cam = true;
    for (int i = 0; i < 10; ++i) CHECK(!gate.update(view, 0.25f));
    CHECK(!gate.slow());
}

TEST(a_frame_time_that_makes_no_sense_changes_nothing) {
    for (const float scale : {0.0f, 0.001f, 1000.0f, -1.0f}) {
        ControlGate gate;
        auto s = at_scale(scale);
        s.cinematic_cam = true;
        CHECK(!run(gate, s, 3.0f));
        CHECK_NEAR(gate.time_scale(), 1.0f, 1e-6f);
    }
}

TEST(the_radio_and_weapon_wheels_show_by_the_time_the_scripts_set) {
    auto s = at_scale(1.0f);
    const auto open_at = [&s](ControlGate& gate, float scale) {
        s.script_scale = scale;
        CHECK(!gate.update(s, kFrame)); // the player drives on
        return gate.wheel_open();
    };
    ControlGate gate;
    CHECK(!open_at(gate, 0.1f)); // never seen at 1: not understood
    CHECK(!open_at(gate, 1.0f));
    CHECK(open_at(gate, 0.1f)); // at once, unlike the measured time
    for (const float other : {1.0f, 0.25f, 0.2f, 0.0f, -1.0f}) CHECK(!open_at(gate, other));
}
