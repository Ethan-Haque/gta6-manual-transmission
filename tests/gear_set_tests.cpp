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

TEST(an_upshift_at_the_redline_stays_in_the_strong_revs) {
    const auto usual = fit_gears(Kind::LightClassic, 5, 15.02f, 4.19f);
    const auto set = fit_gears(Kind::LightClassic, 5, 15.02f, 4.19f, 0.775f); // the '85 Futo
    CHECK_NEAR(set.ratio[1], usual.ratio[1], 0.001f);
    CHECK_NEAR(set.ratio[5], usual.ratio[5], 0.001f);
    CHECK(usual.ratio[1] / usual.ratio[2] > 1.56f);
    for (int i = 1; i < 5; ++i) {
        const float step = set.ratio[i] / set.ratio[i + 1];
        CHECK(step > 1.0f && 0.775f / step >= kStrongRevs - 0.001f);
    }
}

TEST(gears_too_far_apart_for_the_redline_share_the_gap) {
    const auto set = fit_gears(Kind::Sixties, 4, 20.0f, 2.5f, 0.6f);
    const float step = set.ratio[1] / set.ratio[2];
    CHECK_NEAR(set.ratio[2] / set.ratio[3], step, 0.001f);
    CHECK_NEAR(set.ratio[3] / set.ratio[4], step, 0.001f);
}

TEST(a_crawler_gear_keeps_its_gap) {
    const auto usual = fit_gears(Kind::OldPickup, 4, 15.29f, 3.16f), set = fit_gears(Kind::OldPickup, 4, 15.29f, 3.16f, 0.7f);
    CHECK_NEAR(set.ratio[1], usual.ratio[1], 0.001f);
    CHECK_NEAR(set.ratio[2], usual.ratio[2], 0.001f);
    CHECK_NEAR(set.ratio[4], usual.ratio[4], 0.001f);
}

TEST(a_bad_redline_is_the_usual_one) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const auto usual = fit_gears(Kind::Sports, 6, 16.55f, 3.70f);
    CHECK(fit_gears(Kind::Sports, 6, 16.55f, 3.70f, 0.0f) == usual);
    CHECK(fit_gears(Kind::Sports, 6, 16.55f, 3.70f, nan) == usual);
}
