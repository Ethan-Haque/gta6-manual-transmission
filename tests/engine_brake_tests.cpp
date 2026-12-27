#include "test.hpp"

#include "trans/engine_brake.hpp"

#include <limits>

using namespace trans;

namespace {

constexpr float kDt = 1.0f / 140.0f, kFull = 86.0f, kIdle = 850.0f, kMax = 8500.0f;

EngineBrakeInput lifted(float rpm) { return {true, kFull, 0.0f, rpm, kIdle, kMax, rpm, rpm, 0.0f, kDt}; }

float settled(const EngineBrakeInput& in) {
    EngineBrake brake;
    float torque = 0.0f;
    for (int i = 0; i < 100; ++i) torque = brake.update(in);
    return torque;
}

} // namespace

TEST(engine_brake_grows_with_the_revs) {
    CHECK_NEAR(settled(lifted(kMax)), -kFull, 0.01f);
    CHECK_NEAR(settled(lifted(kMax * 1.2f)), -kFull, 0.01f);
    CHECK(settled(lifted(8000.0f)) < 2.0f * settled(lifted(4000.0f)));
    CHECK(settled(lifted(4000.0f)) < settled(lifted(2400.0f)));
}

TEST(engine_brake_leaves_idle_alone) {
    CHECK_EQ(settled(lifted(kIdle)), 0.0f);
    CHECK_EQ(settled(lifted(1.4f * kIdle)), 0.0f);
}

TEST(engine_brake_fades_with_gas) {
    auto in = lifted(6000.0f);
    const float off = settled(in);
    in.throttle = 0.1f;
    CHECK_NEAR(settled(in), 0.5f * off, 0.01f);
    in.throttle = 0.2f;
    CHECK_EQ(settled(in), 0.0f);
    in.throttle = 1.0f;
    CHECK_EQ(settled(in), 0.0f);
}

TEST(engine_brake_eases_in_and_ends_at_once) {
    EngineBrake brake;
    auto in = lifted(kMax);
    CHECK(brake.update(in) > -0.1f * kFull);
    float t = kDt;
    while (brake.update(in) > -0.99f * kFull && t < 1.0f) t += kDt;
    CHECK(t > 0.1f && t < 0.2f);
    in.throttle = 1.0f;
    CHECK_EQ(brake.update(in), 0.0f);
    in.throttle = 0.0f;
    CHECK(brake.update(in) > -0.1f * kFull); // from the start again
    for (int i = 0; i < 100; ++i) brake.update(in);
    in.coupled = false;
    CHECK_EQ(brake.update(in), 0.0f);
    in.coupled = true;
    CHECK(brake.update(in) > -0.1f * kFull);
}

TEST(engine_brake_does_not_lock_the_tyres) {
    auto in = lifted(6000.0f);
    const float gripping = settled(in);
    in.wheel_rpm = 0.95f * in.road_rpm;
    CHECK_NEAR(settled(in), gripping, 0.01f);
    in.wheel_rpm = 0.91f * in.road_rpm;
    CHECK_NEAR(settled(in), 0.5f * gripping, 0.1f);
    in.wheel_rpm = 0.8f * in.road_rpm;
    CHECK_EQ(settled(in), 0.0f);
    in.wheel_rpm = -0.95f * in.road_rpm; // the sign tells only the direction
    CHECK_NEAR(settled(in), gripping, 0.01f);
    in.road_rpm = 0.0f; // not known
    CHECK_NEAR(settled(in), gripping, 0.01f);
}

TEST(engine_brake_leaves_a_drift_alone) {
    auto in = lifted(6000.0f);
    in.slide = 1.0f;
    CHECK_EQ(settled(in), 0.0f);
}

TEST(engine_brake_is_off_without_a_setting_or_sane_numbers) {
    auto in = lifted(6000.0f);
    in.full = 0.0f;
    CHECK_EQ(settled(in), 0.0f);
    in = lifted(6000.0f);
    in.max_rpm = in.idle_rpm = 0.0f;
    CHECK_EQ(settled(in), 0.0f);
    in = lifted(std::numeric_limits<float>::quiet_NaN());
    CHECK_EQ(settled(in), 0.0f);
    in = lifted(6000.0f);
    in.dt = std::numeric_limits<float>::quiet_NaN();
    CHECK_EQ(settled(in), 0.0f);
}
