#include "test.hpp"

#include "trans/drive_input.hpp"

using namespace trans;

TEST(free_roll_releases_the_parking_brake_without_driving) {
    const auto r = apply_intent({0.0f, 0.0f}, {true, false, 0.0f});
    CHECK(r.throttle > 0.0f);
    CHECK(r.throttle < 0.01f);
    CHECK_NEAR(apply_intent({0.0f, 0.0f}, {}).throttle, 0.0f, 1e-9f); // off: the game parks the car
    CHECK_NEAR(apply_intent({0.7f, 0.0f}, {true, false, 0.0f}).throttle, 0.7f, 1e-6f);
}

TEST(selecting_reverse_engages_it_before_the_throttle) {
    CHECK(apply_intent({0.0f, 0.0f}, {true, true, 0.0f}).throttle < 0.0f);
    CHECK_NEAR(apply_intent({-0.5f, 0.0f}, {true, true, 0.0f}).throttle, -0.5f, 1e-6f);
}

TEST(held_brake_stops_the_car_instead_of_letting_it_roll) {
    const auto r = apply_intent({0.0f, 0.0f}, {true, false, 0.6f});
    CHECK_NEAR(r.brake, 0.6f, 1e-6f);
    CHECK_NEAR(r.throttle, 0.0f, 1e-9f);
    CHECK_NEAR(apply_intent({0.0f, 0.9f}, {true, false, 0.6f}).brake, 0.9f, 1e-6f);
}

TEST(automatic_parking_brake_is_released_but_the_players_handbrake_is_not) {
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.13f}, {true, false, 0.0f}).handbrake, 0.0f, 1e-9f);
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.36f}, {true, true, 0.0f}).handbrake, 0.0f, 1e-9f);
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.98f}, {true, false, 0.0f}).handbrake, 0.0f, 1e-9f); // recorded on a steep hill
    DriveIntent pulled{true};
    pulled.pulled = true;
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.285f}, pulled).handbrake, 1.0f, 1e-9f); // recorded: the button at speed
    CHECK_NEAR(apply_intent({1.0f, 0.0f, 0.285f}, pulled).handbrake, 1.0f, 1e-9f);
    CHECK_NEAR(apply_intent({0.0f, 0.5f, 0.285f}, pulled).handbrake, 1.0f, 1e-9f);
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.0f}, pulled).handbrake, 0.0f, 1e-9f); // the game has the controls
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.13f}, {}).handbrake, 0.13f, 1e-6f);              // off or stalled in gear
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.13f}, {true, false, 0.5f}).handbrake, 0.13f, 1e-6f); // braking
}

TEST(a_resting_car_is_held_lightly) {
    DriveIntent rest{true};
    rest.hold = true;
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.0f}, rest).handbrake, kHoldHandbrake, 1e-6f);
    CHECK_NEAR(apply_intent({0.8f, 0.0f, 0.0f}, rest).handbrake, kHoldHandbrake, 1e-6f); // revving in neutral
    rest.pulled = true;
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.285f}, rest).handbrake, 1.0f, 1e-6f);         // the player's own
    rest.pulled = false;
    rest.free_roll = false;
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.0f}, rest).handbrake, 0.0f, 1e-9f);
}

TEST(the_handbrake_holds_whatever_the_pedals_do) {
    DriveIntent parked{true};
    parked.parked = true;
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.0f}, parked).handbrake, 1.0f, 1e-9f);
    parked.hold = true;
    CHECK_NEAR(apply_intent({0.0f, 0.0f, 0.1f}, parked).handbrake, 1.0f, 1e-9f);
    parked.pedals_known = true;
    parked.player_throttle = 0.8f;
    CHECK_NEAR(apply_intent({0.8f, 0.0f, 0.0f}, parked).handbrake, 1.0f, 1e-9f);
    CHECK_NEAR(apply_intent({0.8f, 0.0f, 0.0f}, parked).throttle, 0.8f, 1e-6f);
    parked.keys = true;
    CHECK_NEAR(apply_intent({0.8f, 0.0f, 0.0f}, parked).handbrake, 1.0f, 1e-9f);
    parked.free_roll = false;
    CHECK_NEAR(apply_intent({0.0f, 1.0f, 0.0f}, parked).handbrake, 1.0f, 1e-9f);
}

namespace {
DriveIntent rolling(bool reverse, float throttle, float brake) { return {true, reverse, 0.0f, true, throttle, brake}; }
}

TEST(reverse_touch_does_not_brake_a_car_rolling_forwards) {
    // The game reads the touch as brake 0.1 and keeps the parking brake on.
    const auto r = apply_intent({0.0f, 0.1f, 0.13f}, rolling(true, 0.0f, 0.0f));
    CHECK_NEAR(r.brake, 0.0f, 1e-9f);
    CHECK_NEAR(r.handbrake, 0.0f, 1e-9f);
    CHECK_NEAR(r.throttle, -kThrottleTouch, 1e-6f);
    // Nor does it rev the engine when the game reads it as drive.
    CHECK_NEAR(apply_intent({-0.1f, 0.0f}, rolling(true, 0.0f, 0.0f)).throttle, -kThrottleTouch, 1e-6f);
}

TEST(drive_pedal_against_the_roll_drives_instead_of_braking) {
    const auto back = apply_intent({0.0f, 0.8f}, rolling(true, 0.8f, 0.0f));
    CHECK_NEAR(back.throttle, -0.8f, 1e-6f);
    CHECK_NEAR(back.brake, 0.0f, 1e-9f);
    const auto ahead = apply_intent({0.0f, 0.8f}, rolling(false, 0.8f, 0.0f));
    CHECK_NEAR(ahead.throttle, 0.8f, 1e-6f);
    CHECK_NEAR(ahead.brake, 0.0f, 1e-9f);
}

TEST(the_players_brake_always_brakes) {
    CHECK_NEAR(apply_intent({0.0f, 0.7f}, rolling(false, 0.0f, 0.7f)).brake, 0.7f, 1e-6f);
    CHECK_NEAR(apply_intent({0.0f, 0.7f}, rolling(true, 0.0f, 0.7f)).brake, 0.7f, 1e-6f);
    CHECK_NEAR(apply_intent({0.0f, 0.7f}, {true, false, 0.0f}).brake, 0.7f, 1e-6f); // pedals unknown
}

TEST(roll_touch_never_reaches_the_engine) {
    for (const auto game : {DriveInput{0.1f, 0.0f}, DriveInput{-0.1f, 0.0f}, DriveInput{0.0f, 0.1f}}) {
        CHECK_NEAR(apply_intent(game, rolling(false, 0.0f, 0.0f)).throttle, kThrottleTouch, 1e-6f);
        CHECK_NEAR(apply_intent(game, rolling(true, 0.0f, 0.0f)).throttle, -kThrottleTouch, 1e-6f);
        CHECK_NEAR(apply_intent(game, rolling(false, 0.0f, 0.0f)).brake, 0.0f, 1e-9f);
    }
    // Rolling backwards in neutral or first the game sees reverse; the engine still revs forwards.
    CHECK_NEAR(apply_intent({-0.8f, 0.0f}, rolling(false, 0.8f, 0.0f)).throttle, 0.8f, 1e-6f);
    // The game has taken the controls away: a pressed trigger must not drive.
    CHECK_NEAR(apply_intent({0.0f, 0.0f}, rolling(false, 1.0f, 0.0f)).throttle, kThrottleTouch, 1e-6f);
}

TEST(another_handbrake_button_pulls_without_the_game) {
    DriveIntent pulled{true};
    pulled.own_button = true;
    CHECK_NEAR(apply_intent({0.5f, 0.0f, 0.0f}, pulled).handbrake, 0.0f, 1e-9f); // not held
    pulled.pulled = true;
    CHECK_NEAR(apply_intent({0.5f, 0.0f, 0.0f}, pulled).handbrake, 1.0f, 1e-9f);
}
