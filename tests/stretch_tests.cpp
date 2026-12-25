#include "hud/stretch.hpp"
#include "test.hpp"

TEST(a_frame_of_the_windows_shape_is_not_stretched) {
    CHECK_EQ(stretch::factor(3840, 1600, 3840, 1600), 1.0f);
    CHECK_EQ(stretch::factor(2560, 1440, 3840, 2160), 1.0f); // only larger
    CHECK_EQ(stretch::factor(1366, 768, 1920, 1080), 1.0f);  // 16:9 but for rounding
    CHECK_EQ(stretch::factor(1920, 1080, 0, 0), 1.0f);       // minimized
}

TEST(a_stretched_frame_is_measured) {
    CHECK_NEAR(stretch::factor(3840, 2160, 3840, 1600), 1.35f, 1e-3f); // 16:9 on 21:9
    CHECK_NEAR(stretch::factor(1440, 1080, 1920, 1080), 1.3333f, 1e-3f); // 4:3 on 16:9
    CHECK_NEAR(stretch::factor(3840, 1600, 3840, 2160), 0.7407f, 1e-3f); // narrower
}
