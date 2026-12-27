#include "test.hpp"

#include <limits>

#include "trans/limited.hpp"

using namespace trans;

namespace {
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
}

TEST(limited_gears_come_from_the_game_when_they_make_sense) {
    CHECK_EQ(limited_gears(7, 0), 6);
    CHECK_EQ(limited_gears(2, 0), 1);
    CHECK_EQ(limited_gears(4, -1), 4);
    CHECK_EQ(limited_gears(7, -99), kLimitedGears);
    for (const int count : {-99, 0, 1, 12, 1000000}) CHECK_EQ(limited_gears(count, 0), kLimitedGears);
}

TEST(limited_top_speed_ignores_nonsense) {
    CHECK_NEAR(limited_top_speed(12.0f, 55.0f), 12.0f, 1e-4f);
    for (const float bad : {0.0f, -3.0f, 5000.0f, kNan}) CHECK_NEAR(limited_top_speed(bad, 55.0f), 55.0f, 1e-4f);
}

TEST(each_limited_gear_is_faster_and_the_top_one_is_the_games) {
    CHECK_NEAR(gear_cap(20.0f, 1, 4), 5.0f, 1e-4f);
    CHECK_NEAR(gear_cap(20.0f, 3, 4), 15.0f, 1e-4f);
    CHECK_NEAR(gear_cap(20.0f, 4, 4), 0.0f, 1e-6f);
    CHECK_NEAR(gear_cap(20.0f, kReverse, 4), 5.0f, 1e-4f);
    CHECK_NEAR(gear_cap(20.0f, kReverse, 1), 20.0f, 1e-4f);
    CHECK_NEAR(gear_cap(20.0f, kNeutral, 4), 0.0f, 1e-6f);
    CHECK_NEAR(gear_cap(kNan, 1, 4), 0.0f, 1e-6f);
    CHECK_NEAR(gear_cap(20.0f, 1, 0), 0.0f, 1e-6f);
}

TEST(the_gas_fades_out_at_the_cap) {
    CHECK_NEAR(cap_drive(0.0f, 5.0f), 1.0f, 1e-4f);
    CHECK_NEAR(cap_drive(4.6f, 5.0f), 1.0f, 1e-3f);
    CHECK_NEAR(cap_drive(4.8f, 5.0f), 0.5f, 1e-3f);
    CHECK_NEAR(cap_drive(5.0f, 5.0f), 0.0f, 1e-4f);
    CHECK_NEAR(cap_drive(30.0f, 5.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cap_drive(-30.0f, 5.0f), 1.0f, 1e-6f); // rolling the other way
    CHECK_NEAR(cap_drive(30.0f, 0.0f), 1.0f, 1e-6f);  // no cap
    CHECK_NEAR(cap_drive(kNan, 5.0f), 1.0f, 1e-6f);
}
