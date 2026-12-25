#include "test.hpp"

#include "trans/parking.hpp"

#include <limits>

using namespace trans;

TEST(a_car_left_in_gear_stalls) {
    CHECK(stalls_when_left(1, true, false));
    CHECK(stalls_when_left(-1, true, false));
    CHECK(!stalls_when_left(0, true, false));  // neutral
    CHECK(!stalls_when_left(1, false, false)); // stalling is off
    CHECK(!stalls_when_left(1, true, true));   // no clutch pedal
}

TEST(a_left_car_rolls_out_and_is_held_until_someone_gets_in) {
    ParkingBrake brake;
    CHECK(!brake.update(0.0f, false)); // nothing was left
    brake.leave(false);
    CHECK(!brake.update(9.0f, false));
    CHECK(!brake.update(std::numeric_limits<float>::quiet_NaN(), false));
    CHECK(!brake.update(2.5f, false));
    CHECK(brake.update(0.8f, false));
    CHECK(brake.update(1.5f, false)); // and stays held
    CHECK(!brake.update(0.0f, true));
    CHECK(!brake.watching());
    CHECK(!brake.update(0.0f, false));
    brake.leave(true); // in gear, as recorded
    CHECK(brake.update(2.5f, false));
}

TEST(a_car_at_rest_is_held_on_gentle_slopes_only) {
    RestHold hold;
    CHECK(!hold.update(0.0f, 0.064f, 0.0f)); // a hill
    CHECK(!hold.update(0.3f, 0.007f, 0.0f)); // still rolling out
    CHECK(hold.update(0.1f, 0.007f, 0.0f));
    hold.release();
    CHECK(hold.update(0.09f, -0.029f, 0.0f)); // recorded: it crept there
    CHECK(hold.update(-0.1f, -0.007f, 0.0f));
    hold.release();
    CHECK(!hold.update(0.3f, 0.0f, 0.0f));
}

TEST(the_hold_does_not_flicker_at_its_limits) {
    RestHold hold;
    CHECK(!hold.update(0.0f, 0.055f, 0.0f));
    CHECK(hold.update(0.0f, 0.049f, 0.0f));
    CHECK(hold.update(0.3f, 0.055f, 0.0f));
    CHECK(!hold.update(0.0f, 0.065f, 0.0f));
    CHECK(!hold.update(0.0f, 0.055f, 0.0f));
    CHECK(hold.update(0.0f, 0.0f, 0.0f));
    CHECK(!hold.update(0.5f, 0.0f, 0.0f)); // pushed
    CHECK(!hold.update(0.3f, 0.0f, 0.0f));
}

TEST(the_hold_lets_go_when_the_clutch_bites) {
    RestHold hold;
    CHECK(hold.update(0.0f, 0.0f, 0.04f));
    CHECK(!hold.update(0.0f, 0.0f, 0.05f));
    CHECK(!hold.update(0.0f, 0.0f, 1.0f));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(hold.update(0.0f, 0.0f, 0.0f));
    CHECK(!hold.update(nan, 0.0f, 0.0f));
    CHECK(!hold.update(0.0f, nan, 0.0f));
}

TEST(a_held_car_is_put_to_sleep_once_it_has_settled) {
    Settle settle;
    const auto after = [&settle](bool held, float speed, float seconds) {
        bool sleep = false;
        for (float t = 0.0f; t < seconds; t += 0.01f) sleep = settle.update(held, speed, 0.01f);
        return sleep;
    };
    CHECK(!after(true, 0.12f, 1.0f)); // still bouncing
    CHECK(!after(true, 0.05f, 0.05f));
    CHECK(after(true, 0.05f, 0.1f));
    CHECK(!settle.update(true, 0.0f, 0.01f)); // sleeps already
    CHECK(settle.update(true, 0.01f, 0.01f)); // something woke it
    CHECK(!settle.update(false, 0.01f, 0.01f));
    CHECK(!settle.update(true, 0.01f, 0.01f));
    CHECK(!after(true, std::numeric_limits<float>::quiet_NaN(), 1.0f));
}

TEST(rolling_drag_leaves_a_creeping_cars_wheels_free) {
    CHECK_NEAR(rolling_brake(0.0f), 0.0f, 1e-9f);
    CHECK_NEAR(rolling_brake(-0.5f), 0.0f, 1e-9f);
    CHECK_NEAR(rolling_brake(1.25f), 0.0075f, 1e-6f);
    CHECK_NEAR(rolling_brake(2.0f), 0.015f, 1e-6f);
    CHECK_NEAR(rolling_brake(-10.0f), 0.015f, 1e-6f);
}

TEST(a_stuck_wheel_turns_with_the_road) {
    CHECK_NEAR(freed_wheel(0.0f, 0.3f, 0.3f), 1.0f, 1e-6f);
    CHECK_NEAR(freed_wheel(-0.0f, -0.3f, 0.3f), -1.0f, 1e-6f);
    CHECK_NEAR(freed_wheel(0.9f, 0.3f, 0.3f), 0.9f, 1e-6f);  // turning already
    CHECK_NEAR(freed_wheel(-5.0f, 0.3f, 0.3f), -5.0f, 1e-6f); // spinning
    CHECK_NEAR(freed_wheel(0.0f, 0.01f, 0.3f), 0.0f, 1e-9f); // standing
    CHECK_NEAR(freed_wheel(0.0f, 5.0f, 0.3f), 0.0f, 1e-9f);  // locked at speed: not this
    CHECK_NEAR(freed_wheel(0.0f, 0.3f, 0.0f), 0.0f, 1e-9f);
    CHECK_NEAR(freed_wheel(0.0f, std::numeric_limits<float>::quiet_NaN(), 0.3f), 0.0f, 1e-9f);
}
