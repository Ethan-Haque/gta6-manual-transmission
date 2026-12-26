#include "test.hpp"

#include "trans/gear_hold.hpp"

using namespace trans;

TEST(ratio_passes_through_zero_between_forward_and_reverse) {
    CHECK_NEAR(next_ratio(16.74f, -12.28f), 0.0f, 1e-9f);
    CHECK_NEAR(next_ratio(0.0f, -12.28f), -12.28f, 1e-6f);
    CHECK_NEAR(next_ratio(-12.28f, 16.74f), 0.0f, 1e-9f);
    CHECK_NEAR(next_ratio(16.74f, 10.40f), 10.40f, 1e-6f); // between forward gears: straight across
    CHECK_NEAR(next_ratio(-12.28f, -12.28f), -12.28f, 1e-6f);
}

TEST(a_bike_without_reverse_starts_at_gear_0) {
    CHECK_EQ(trans::gear_index(1, 0), 1); // a car
    CHECK_EQ(trans::forward_gears(7, 0), 6);
    CHECK_EQ(trans::gear_index(1, -1), 0); // recorded on a bike with 4 gears
    CHECK_EQ(trans::gear_index(4, -1), 3);
    CHECK_EQ(trans::forward_gears(4, -1), 4);
    CHECK_EQ(trans::forward_gears(4, -99), 0); // not known
    CHECK_EQ(trans::forward_gears(1, 0), 0);
}

TEST(the_game_is_never_told_of_a_gear_it_does_not_have) {
    CHECK_EQ(trans::game_gear(4, 3), 3);
    CHECK_EQ(trans::game_gear(3, 3), 3);
    CHECK_EQ(trans::game_gear(1, 3), 1);
    CHECK_EQ(trans::game_gear(4, 0), 4); // not known: as it is
}
