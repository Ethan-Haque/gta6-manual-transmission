#include "test.hpp"

#include "trans/engine_sound.hpp"

#include <limits>

using namespace trans;

TEST(coasting_is_heard_after_a_short_fade) {
    CoastSound sound;
    CHECK_NEAR(sound.update(1.0f, 0.8f, 0.5f, 0.016f), 1.0f, 1e-6f);
    CHECK_NEAR(sound.update(0.0f, 0.8f, 0.5f, 0.016f), 0.0f, 1e-6f); // the game sees the lift-off
    float last = 0.0f;
    for (int i = 0; i < 30; ++i) {
        const float heard = sound.update(0.0f, 0.8f, 0.5f, 0.016f);
        CHECK(heard >= last);
        CHECK(heard - last < 0.1f); // no click
        last = heard;
    }
    CHECK_NEAR(last, 0.5f, 1e-6f);
}

TEST(coast_sound_never_lowers_the_real_load) {
    CoastSound sound;
    for (int i = 0; i < 50; ++i) CHECK(sound.update(0.3f, 0.9f, 0.5f, 0.016f) >= 0.3f);
    CHECK_NEAR(sound.update(0.7f, 0.9f, 0.5f, 0.016f), 0.7f, 1e-6f);
    for (int i = 0; i < 50; ++i) CHECK(sound.update(-0.2f, 0.9f, 0.5f, 0.016f) <= -0.2f); // reverse
}

TEST(coast_sound_leaves_idle_and_zero_amount_alone) {
    CoastSound idle, off;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (int i = 0; i < 50; ++i) {
        CHECK_NEAR(idle.update(0.0f, 0.02f, 1.0f, 0.016f), 0.0f, 1e-6f);
        CHECK_NEAR(off.update(0.0f, 0.9f, 0.0f, 0.016f), 0.0f, 1e-6f);
        CHECK_NEAR(off.update(0.0f, nan, 0.5f, 0.016f), 0.0f, 1e-6f);
        CHECK_NEAR(off.update(0.0f, 0.9f, nan, 0.016f), 0.0f, 1e-6f);
    }
}
