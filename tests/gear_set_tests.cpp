#include "test.hpp"

#include "trans/gear_set.hpp"

#include <limits>

using namespace trans;

TEST(real_gears_keep_the_top_and_stay_near_the_first) {
    for (int k = 0; k < kKinds; ++k)
        for (int gears = 3; gears <= 6; ++gears)
            for (const float first : {8.32f, 13.73f, 15.02f, 28.89f})
                for (const float spread : {2.0f, 2.55f, 4.0f, 7.5f}) {
                    const auto set = fit_gears(static_cast<Kind>(k), gears, first, first / spread);
                    CHECK_EQ(set.count, gears);
                    CHECK_NEAR(set.ratio[gears], first / spread, 0.001f);
                    CHECK(set.ratio[1] <= 1.151f * first && set.ratio[1] >= 0.799f * first);
                    for (int i = 2; i <= gears; ++i) CHECK(set.ratio[i] < set.ratio[i - 1]);
                }
}

TEST(no_gear_set_without_a_real_box_or_good_numbers) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK_EQ(fit_gears(Kind::Truck, 0, 13.8f, 2.0f).count, 0);
    CHECK_EQ(fit_gears(Kind::Sports, 8, 13.8f, 2.0f).count, 0);
    CHECK_EQ(fit_gears(Kind::Sports, 6, nan, 2.0f).count, 0);
    CHECK_EQ(fit_gears(Kind::Sports, 6, 13.8f, 0.0f).count, 0);
    CHECK_EQ(fit_gears(Kind::Sports, 6, 0.0f, 0.0f).count, 0);
    CHECK_EQ(fit_gears(Kind::Sports, 6, 2.0f, 2.0f).count, 0);
}

TEST(an_old_muscle_car_gets_its_four_speed) {
    const auto set = fit_gears(Kind::OldMuscle, 4, 8.32f, 3.26f); // three gears in the game
    CHECK_NEAR(set.ratio[1], 8.22f, 0.1f);
    CHECK_NEAR(set.ratio[2], 6.13f, 0.1f);
    CHECK_NEAR(set.ratio[4], 3.26f, 0.01f);
}
