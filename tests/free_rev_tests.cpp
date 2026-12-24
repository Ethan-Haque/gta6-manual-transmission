#include "test.hpp"

#include "trans/free_rev.hpp"

#include <limits>

using namespace trans;

namespace {
// Seconds until the revs reach `goal`.
float time_to(float from, float goal, float throttle, float dt) {
    FreeRev engine;
    float rpm = from;
    for (float t = 0.0f; t < 5.0f; t += dt) {
        if (goal > from ? rpm >= goal : rpm <= goal) return t;
        rpm = engine.update(rpm, throttle, 1000.0f, 6000.0f, dt, {});
    }
    return 99.0f;
}
}

TEST(free_revs_follow_the_pedal) {
    for (const float dt : {1.0f / 40.0f, 1.0f / 130.0f}) {
        CHECK_NEAR(time_to(1000.0f, 5990.0f, 1.0f, dt), 0.5f, 0.04f);
        CHECK(time_to(2500.0f, 5000.0f, 1.0f, dt) < 0.3f); // a blip for a downshift
        CHECK_NEAR(time_to(6000.0f, 1010.0f, 0.0f, dt), 0.9f, 0.15f);
    }
}

TEST(free_revs_ignore_what_the_game_does_to_them) {
    FreeRev engine;
    const float first = engine.update(3000.0f, 0.0f, 1000.0f, 6000.0f, 0.01f, {});
    CHECK(engine.update(first + 300.0f, 0.0f, 1000.0f, 6000.0f, 0.01f, {}) < first); // its jump on a downshift
    engine.release();
    CHECK_NEAR(engine.update(5000.0f, 0.0f, 1000.0f, 6000.0f, 0.0f, {}), 5000.0f, 1e-3f); // taken over again
}

TEST(free_revs_stay_between_idle_and_the_limiter) {
    FreeRev engine;
    float rpm = 1000.0f, low = 6000.0f;
    for (int i = 0; i < 200; ++i) {
        rpm = engine.update(rpm, 1.0f, 1000.0f, 6000.0f, 0.008f, {});
        CHECK(rpm <= 6000.0f);
        if (i > 100) low = std::min(low, rpm);
    }
    CHECK(low < 5900.0f); // bounces off the limiter
    CHECK(low > 5400.0f);
    for (int i = 0; i < 400; ++i) rpm = engine.update(rpm, 0.0f, 1000.0f, 6000.0f, 0.008f, {});
    CHECK_NEAR(rpm, 1000.0f, 1e-3f);
}

TEST(free_revs_survive_bad_numbers) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    FreeRev engine;
    CHECK_NEAR(engine.update(2000.0f, 1.0f, 0.0f, 0.0f, 0.01f, {}), 2000.0f, 1e-3f);
    const float rpm = engine.update(2000.0f, nan, 1000.0f, 6000.0f, nan, {});
    CHECK_NEAR(rpm, 2000.0f, 1e-3f);
    CHECK(engine.update(2000.0f, nan, 1000.0f, 6000.0f, 0.01f, {}) < 2000.0f);
}
