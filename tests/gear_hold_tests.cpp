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
