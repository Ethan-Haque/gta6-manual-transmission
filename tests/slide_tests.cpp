#include "test.hpp"

#include "trans/slide.hpp"

#include <cstdio>
#include <limits>

using namespace trans;

namespace {

constexpr float kSteps[]{1.0f / 60.0f, 1.0f / 140.0f};
constexpr float kMax = 7100.0f, kCar = 1300.0f;

SlideInput lifted(float engine, float dt) {
    return {1.0f, 0.5f, 1.0f, 0.0f, 0.0f, false, true, engine, engine, kCar, kMax, dt};
}

// Seconds until the wheels are down to the car's speed; they follow the engine with one step's delay.
float hold(float momentum, float slide, float dt) {
    SlideEngine model;
    float engine = 6800.0f, wheels = engine;
    for (float t = 0.0f; t < 5.0f; t += dt) {
        auto in = lifted(engine, dt);
        in.momentum = momentum;
        in.slide = slide;
        in.wheel_rpm = wheels;
        const auto out = model.update(in);
        if (!out.active) return t;
        CHECK(out.rpm <= engine); // never spins them up
        CHECK(out.engagement >= 1.0f && out.engagement <= 2.5f);
        wheels = engine;
        engine = out.rpm;
    }
    return 99.0f;
}

} // namespace

TEST(slide_starts_with_the_angle_and_only_forwards) {
    SlideAmount s;
    CHECK_NEAR(s.update(0.5f, 20.0f, true, 0.01f), 0.0f, 1e-6f);  // straight
    CHECK_NEAR(s.update(1.0f, 1.0f, true, 0.01f), 0.0f, 1e-6f);   // too slow
    CHECK_NEAR(s.update(5.0f, -10.0f, true, 0.01f), 0.0f, 1e-6f); // backwards
    CHECK_NEAR(s.update(8.0f, 15.0f, false, 0.01f), 0.0f, 1e-6f); // neutral or reverse
    CHECK_NEAR(s.update(8.0f, 15.0f, true, 0.01f), 1.0f, 1e-6f);
    CHECK_NEAR(SlideAmount{}.update(-8.0f, 15.0f, true, 0.01f), 1.0f, 1e-6f);
}

TEST(slide_survives_a_change_of_direction_but_not_driving_on) {
    SlideAmount s;
    s.update(8.0f, 15.0f, true, 0.01f);
    float now = 1.0f;
    for (int i = 0; i < 15; ++i) now = s.update(0.0f, 17.0f, true, 0.01f);
    CHECK(now > 0.5f);
    for (int i = 0; i < 30; ++i) now = s.update(0.0f, 17.0f, true, 0.01f);
    CHECK_NEAR(now, 0.0f, 1e-6f);
}

TEST(revs_last_longer_off_the_gas_in_a_slide) {
    for (const float dt : kSteps) {
        const float normal = hold(0.5f, 1.0f, dt), full = hold(1.0f, 1.0f, dt), slight = hold(0.5f, 0.3f, dt);
        std::printf("    6800 rpm fade in %.2f s, at most %.2f s\n", normal, full);
        CHECK(normal > 0.7f && normal < 1.1f); // 0.3 s in the game
        CHECK(full > normal * 1.5f);
        CHECK(slight < normal);
    }
}

TEST(no_drift_momentum_when_straight_or_switched_off) {
    CHECK_NEAR(hold(0.5f, 0.0f, kSteps[1]), 0.0f, 1e-6f);
    CHECK_NEAR(hold(0.0f, 1.0f, kSteps[1]), 0.0f, 1e-6f);
}

TEST(drift_momentum_needs_joined_and_spinning_wheels) {
    auto in = lifted(6800.0f, kSteps[1]);
    in.joined = false;
    CHECK(!SlideEngine{}.update(in).active);
    CHECK(!SlideEngine{}.update(lifted(kCar + 300.0f, kSteps[1])).active);
}

TEST(gas_brake_and_clutch_end_drift_momentum) {
    for (int what = 0; what < 3; ++what) {
        SlideEngine model;
        auto in = lifted(6800.0f, kSteps[1]);
        CHECK(model.update(in).active);
        if (what == 0) in.throttle = in.engine_throttle = 0.5f;
        if (what == 1) in.braking = true;
        if (what == 2) in.engagement = 0.0f;
        const auto out = model.update(in);
        CHECK(!out.active);
        CHECK_EQ(out.ended, what != 2); // the pressed clutch is not handed over as joined
        CHECK(!model.update(in).ended); // told once
    }
}

TEST(gas_hands_over_without_a_drop) {
    for (const float dt : kSteps) {
        SlideEngine model;
        auto in = lifted(6800.0f, dt);
        float rpm = model.update(in).rpm;
        in.throttle = 0.2f; // light gas: slower still, no hand over
        const auto light = model.update(in);
        CHECK(light.active);
        CHECK(rpm - light.rpm < 6000.0f * dt * 0.6f);
        rpm = light.rpm;
        in.throttle = 1.0f; // the game's engine has not reacted yet
        const auto waiting = model.update(in);
        CHECK(waiting.active);
        CHECK_NEAR(waiting.rpm, rpm, 1e-2f);
        in.engine_throttle = 0.7f;
        CHECK(model.update(in).ended);
    }
    SlideEngine model; // the engine never reacts, as at the limiter
    auto in = lifted(6800.0f, kSteps[1]);
    model.update(in);
    in.throttle = 1.0f;
    float t = 0.0f;
    while (t < 1.0f && model.update(in).active) t += kSteps[1];
    CHECK(t < 0.15f);
}

TEST(clutch_holds_harder_when_the_tyres_pull_the_wheels_away) {
    SlideEngine model;
    auto in = lifted(6800.0f, kSteps[1]);
    const float close = model.update(in).engagement;
    in.wheel_rpm = 6000.0f;
    CHECK(model.update(in).engagement > close + 1.0f);
}

TEST(slide_survives_bad_numbers) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK_NEAR(SlideAmount{}.update(nan, 10.0f, true, 0.01f), 0.0f, 1e-6f);
    auto in = lifted(6800.0f, kSteps[1]);
    in.wheel_rpm = nan;
    CHECK(!SlideEngine{}.update(in).active);
    in = lifted(6800.0f, 0.0f);
    in.max_rpm = 0.0f;
    CHECK(!SlideEngine{}.update(in).active);
}

// Recorded: a clutch kick right after the handbrake took half a second to spin the wheels, as the car still went straight.
TEST(the_handbrake_counts_as_a_slide_until_shortly_after) {
    SlideAmount s;
    CHECK_NEAR(s.update(0.0f, 10.0f, true, 0.01f, true), 1.0f, 1e-6f);
    float now = 1.0f;
    for (int i = 0; i < 20; ++i) now = s.update(0.0f, 9.0f, true, 0.01f);
    CHECK(now > 0.4f);
    for (int i = 0; i < 30; ++i) now = s.update(0.0f, 9.0f, true, 0.01f);
    CHECK_NEAR(now, 0.0f, 1e-6f);
    CHECK_NEAR(SlideAmount{}.update(0.0f, 1.0f, true, 0.01f, true), 0.0f, 1e-6f);   // standing: a burnout or parking
    CHECK_NEAR(SlideAmount{}.update(0.0f, -10.0f, true, 0.01f, true), 0.0f, 1e-6f); // backwards
    CHECK_NEAR(SlideAmount{}.update(0.0f, 10.0f, false, 0.01f, true), 0.0f, 1e-6f); // neutral
}
