#include "test.hpp"

#include "trans/gearbox.hpp"
#include "trans/redline.hpp"

#include <limits>

using namespace trans;

TEST(the_redline_is_a_share_of_the_engines_range) {
    CHECK_NEAR(redline_share(5500.0f, 7100.0f), 0.775f, 0.001f);
}

TEST(red_the_engine_cannot_reach_is_the_end_of_its_range) {
    CHECK_EQ(redline_share(10000.0f, 8700.0f), kHighestRedline); // the Vitello
    CHECK_EQ(redline_share(7100.0f, 7100.0f), kHighestRedline);
}

TEST(numbers_that_cannot_be_a_redline_are_left_out) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK_EQ(redline_share(0.0f, 7100.0f), 0.0f);
    CHECK_EQ(redline_share(2000.0f, 7100.0f), 0.0f);
    CHECK_EQ(redline_share(5500.0f, 0.0f), 0.0f);
    CHECK_EQ(redline_share(nan, 7100.0f), 0.0f);
    CHECK_EQ(redline_share(5500.0f, nan), 0.0f);
}

TEST(the_players_own_shift_point_counts_in_every_car) {
    CHECK_EQ(GearboxConfig{}.shift_light_rpm, kUsualRedline); // or no car would get its own
    CHECK_EQ(shift_point(0.775f, kUsualRedline), 0.775f);
    CHECK_EQ(shift_point(0.0f, kUsualRedline), kUsualRedline);
    CHECK_EQ(shift_point(0.775f, 0.85f), 0.85f);
}
