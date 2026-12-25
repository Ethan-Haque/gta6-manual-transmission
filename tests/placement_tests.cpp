#include "test.hpp"

#include "re/placement.hpp"

#include <limits>

using namespace re;

TEST(a_placement_is_recognised_by_the_way_it_looks) {
    const float good[16]{0.6f, -0.8f, 0, 0, 0.8f, 0.6f, 0, 0, 0, 0, 1, 0, 1200.0f, -340.0f, 12.0f, 1};
    CHECK(is_placement(good, {0.8f, 0.6f, 0.0f}));
    CHECK(!is_placement(good, {0.6f, 0.8f, 0.0f})); // looks elsewhere
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(!is_placement(good, {nan, 0.6f, 0.0f}));
}

TEST(other_numbers_are_no_placement) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float skewed[16]{1, 0, 0, 0, 0.8f, 0.6f, 0, 0, 0, 0, 1, 0, 1200.0f, -340.0f, 12.0f, 1};
    const float bare[16]{0.6f, -0.8f, 0, 0, 0.8f, 0.6f, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const float lost[16]{0.6f, -0.8f, 0, 0, 0.8f, 0.6f, 0, 0, 0, 0, 1, 0, nan, -340.0f, 12.0f, 1};
    const float broken[16]{nan, -0.8f, 0, 0, 0.8f, 0.6f, 0, 0, 0, 0, 1, 0, 1200.0f, -340.0f, 12.0f, 1};
    CHECK(!is_placement(skewed, {0.8f, 0.6f, 0.0f}));
    CHECK(!is_placement(bare, {0.8f, 0.6f, 0.0f}));
    CHECK(!is_placement(lost, {0.8f, 0.6f, 0.0f}));
    CHECK(!is_placement(broken, {0.8f, 0.6f, 0.0f}));
}
