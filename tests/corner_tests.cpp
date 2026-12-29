#include "hud/corner.hpp"
#include "test.hpp"

TEST(only_a_frame_wider_than_16_9_has_empty_sides) {
    CHECK_NEAR(corner::side(1920, 1080, 1.0f), 0.0f, 1e-3f);
    CHECK_NEAR(corner::side(1440, 1080, 1.0f), 0.0f, 1e-3f);  // 4:3
    CHECK_NEAR(corner::side(3840, 2160, 1.35f), 0.0f, 1e-3f); // 16:9, stretched over a 21:9 window
    CHECK_NEAR(corner::side(3840, 1600, 1.0f), 497.8f, 0.1f);
    CHECK_NEAR(corner::side(5120, 1440, 1.0f), 1280.0f, 0.1f);
    CHECK_NEAR(corner::side(3840, 1600, 0.5f), 248.9f, 0.1f);
}

TEST(the_gauge_moves_left_of_a_menu_at_the_screens_edge) {
    CHECK_NEAR(corner::dodge({1651, 1875}, {1457, 1920}, 14, 1920), 432.0f, 1e-3f);
    CHECK_EQ(corner::dodge({883, 1107}, {1457, 1920}, 14, 1920), 0.0f); // bottom centre
}

TEST(the_gauge_takes_the_shorter_way_around_a_centred_menu) {
    CHECK_NEAR(corner::dodge({2229, 2453}, {1793, 2256}, 14, 2592), -41.0f, 1e-3f);
    CHECK_NEAR(corner::dodge({1700, 1924}, {1793, 2256}, 14, 2592), 145.0f, 1e-3f); // left is shorter
    CHECK_NEAR(corner::dodge({2229, 2587}, {1793, 2256}, 14, 2592), 808.0f, 1e-3f); // no room on the right
    CHECK_EQ(corner::dodge({3302, 3526}, {2417, 2880}, 14, 3840), 0.0f);            // 32:9: clear of it already
}
