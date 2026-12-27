#include "test.hpp"

#include "trans/left_steering.hpp"

#include <limits>

using namespace trans;

namespace {
constexpr float kDt = 1.0f / 60.0f;
constexpr GameDrives kRecorded{0.0f, 0.0f, 0.585f, 0.130158f, 0.130158f}; // climbing out at 2.2 m/s
}

TEST(climbing_out_of_a_rolling_car_shows_in_what_the_game_gives_it) {
    ClimbingOut out;
    CHECK(!out.update({0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, false, 3.1f)); // coasting
    CHECK(out.update({0.0f, 0.0f, 0.585f, -0.003349f, -0.003349f}, false, 3.0f));
    CHECK(out.update(kRecorded, false, 2.2f));
    CHECK(out.update(kRecorded, false, 0.0f)); // it has stopped meanwhile
    CHECK(!out.update({0.4f, 0.0f, 0.0f, 0.0f, 0.0f}, false, 0.0f)); // back at the controls
    CHECK(!out.update(kRecorded, false, 0.0f));
}

TEST(a_driver_who_stays_is_not_climbing_out) {
    ClimbingOut out;
    CHECK(!out.update({0.0f, 0.0f, 0.585f, 0.627f, 1.0f}, false, 3.0f)); // steers
    CHECK(!out.update({0.0f, 0.0f, 0.585f, 0.0f, 0.0f}, true, 3.0f));    // pulls the handbrake
    CHECK(!out.update({0.0f, 0.0f, 0.585f, 0.0f, 0.0f}, false, 0.0f));   // stands on a slope
    CHECK(!out.update({0.0f, 0.3f, 0.585f, 0.0f, 0.0f}, false, 3.0f));   // brakes
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(!out.update({0.0f, 0.0f, 0.585f, nan, nan}, false, 3.0f));
}

TEST(a_driver_who_stalls_while_rolling_is_not_climbing_out) {
    ClimbingOut out;
    CHECK(!out.update({0.3f, 0.0f, 0.0f, 0.0f, 0.0f}, false, 2.2f, true));
    CHECK(!out.update(kRecorded, false, 2.1f, false)); // stalled
    CHECK(!out.update({0.0f, 0.0f, 0.585f, 0.8f, 1.0f}, false, 2.0f, false)); // steers, up to the lock
    CHECK(!out.update({0.0f, 0.0f, 0.585f, 1.0f, 1.0f}, false, 1.9f, false));
    CHECK(!out.update(kRecorded, false, 1.8f, true));  // it runs again; the game gives the pedals back a moment later
    CHECK(!out.update({0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, false, 1.8f, true));
    CHECK(out.update(kRecorded, false, 1.8f, true));   // now they do climb out
    CHECK(out.update(kRecorded, false, 1.5f, false));  // and the engine dies meanwhile
}

TEST(climbing_out_ends_with_the_car) {
    ClimbingOut out;
    CHECK(out.update(kRecorded, false, 2.2f));
    out.reset();
    CHECK(!out.update(kRecorded, false, 0.0f));
}

TEST(with_a_driver_the_steering_is_the_games) {
    LeftSteering steering;
    for (const float game : {0.0f, 0.5f, -0.8f, 0.1f}) CHECK_NEAR(steering.update(game, false, kDt), game, 1e-6f);
}

TEST(a_car_that_was_left_straightens_whatever_the_game_steers) {
    LeftSteering steering;
    (void)steering.update(0.6f, false, kDt);
    float last = 0.6f;
    for (int i = 0; i < 60; ++i) {
        const float now = steering.update(i % 2 ? 1.0f : -1.0f, true, kDt);
        CHECK(now < last); // no jump, and no way back
        CHECK(now >= 0.0f);
        last = now;
    }
    CHECK(last < 0.01f);
}

TEST(a_new_driver_steers_at_once) {
    LeftSteering steering;
    (void)steering.update(-0.6f, false, kDt);
    for (int i = 0; i < 60; ++i) (void)steering.update(-0.6f, true, kDt);
    CHECK_NEAR(steering.update(-0.4f, false, kDt), -0.4f, 1e-6f);
}

TEST(steering_that_is_no_number_counts_as_straight) {
    LeftSteering steering;
    CHECK_NEAR(steering.update(std::numeric_limits<float>::quiet_NaN(), false, kDt), 0.0f, 1e-6f);
    CHECK_NEAR(steering.update(std::numeric_limits<float>::quiet_NaN(), true, kDt), 0.0f, 1e-6f);
}
