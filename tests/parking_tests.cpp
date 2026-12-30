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

TEST(a_resting_car_is_left_asleep) {
    Waker waker;
    CHECK(!waker.update(true, 0.0f, 0.0f, false));
    CHECK(!waker.update(true, 0.1f, 0.0f, false));
    CHECK(!waker.update(true, 0.0f, 1.0f, false)); // stalled in gear, the brake holds it
}

TEST(a_car_wakes_once_when_it_is_let_go) {
    Waker waker;
    CHECK(!waker.update(false, 0.0f, 0.0f, false)); // it never rested: a hill
    CHECK(!waker.update(true, 0.0f, 0.0f, false));
    CHECK(waker.update(false, 0.0f, 0.0f, false));
    CHECK(!waker.update(false, 0.0f, 0.0f, false));
}

TEST(a_slow_car_is_kept_awake_while_something_moves_it) {
    Waker waker;
    for (int i = 0; i < 5; ++i) {
        CHECK(waker.update(false, 0.02f, 0.05f, false)); // the clutch bites
        CHECK(waker.update(false, -0.02f, 0.0f, true));  // the starter
    }
    CHECK(!waker.update(false, 1.5f, 1.0f, false)); // it drives
    CHECK(!waker.update(false, std::numeric_limits<float>::quiet_NaN(), 1.0f, false));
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
