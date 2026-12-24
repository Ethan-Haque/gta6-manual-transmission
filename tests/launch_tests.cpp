#include "test.hpp"

#include "trans/launch.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace trans;

namespace {
constexpr float kIdle = 850.0f, kMax = 5200.0f, kPeak = 386.0f; // a recorded car
constexpr float kRadius = 0.33f, kMass = 1500.0f;

// That car, with the game's clutch: 0.85 x engagement x peak torque, and an engine that never drops below idle.
struct Car {
    float dt{1.0f / 140.0f};
    float ratio{11.23f};
    float speed{}, rpm{kIdle}; // m/s, and the game's engine
    float throttle{}, brake{}; // brake in m/s2
    float top{};               // highest speed seen
    float lowest{kMax};        // revs
    LaunchEngine launch;
    LaunchConfig config{};
    LaunchOutput out{};

    [[nodiscard]] float wheels() const { return speed / kRadius * ratio * 9.5493f; }

    void step(float pedal) {
        const float curve = 0.67f + 0.33f * std::min(1.0f, (rpm - kIdle) / 1500.0f);
        const float torque = -10.5f + throttle * (curve * kPeak + 10.5f);
        out = launch.update({pedal, throttle, rpm, wheels(), kIdle, kMax, torque, kPeak, dt, false}, config);
        float drive = 0.0f;
        if (out.active) {
            rpm = std::max(out.rpm, kIdle);
            const float gap = rpm - wheels();
            drive = out.engagement * 0.85f * kPeak * (gap > 0.0f ? 1.0f : gap < 0.0f ? -1.0f : 0.0f);
            lowest = std::min(lowest, out.rpm);
        }
        speed += (drive * ratio / kRadius / kMass - 0.15f) * dt;
        speed = std::max(0.0f, speed - brake * dt);
        top = std::max(top, speed);
    }

    // Lets a clutch button go. Seconds until the engine died or caught the wheels, negative for neither.
    float drop(float seconds, float ramp = 0.1f) {
        for (float t = 0.0f; t < seconds; t += dt) {
            step(std::min(1.0f, 0.15f + t / ramp));
            if (out.died || out.met) return t;
        }
        return -1.0f;
    }
};
constexpr float kRates[]{1.0f / 60.0f, 1.0f / 140.0f};
}

TEST(dropped_clutch_without_gas_lurches_and_dies) {
    for (const float dt : kRates) {
        Car car;
        car.dt = dt;
        const float t = car.drop(3.0f);
        std::printf("    died after %.2f s at %.2f m/s\n", t, car.top);
        CHECK(car.out.died);
        CHECK(t > 0.1f);
        CHECK(t < 0.6f);
        CHECK(car.top > 0.8f);  // a real jump
        CHECK(car.top < 1.8f);  // but is not driven off: idle in first is 2.6 m/s
        CHECK_NEAR(car.out.engagement, 0.0f, 1e-6f);
    }
}

TEST(pull_follows_the_gas) {
    for (const float dt : kRates) {
        float previous = 99.0f;
        for (const float gas : {0.15f, 0.3f, 0.6f, 1.0f}) {
            Car car;
            car.dt = dt;
            car.throttle = gas;
            const float t = car.drop(12.0f);
            std::printf("    gas %.1f: together after %.2f s, lowest revs %.0f\n", gas, t, car.lowest);
            CHECK(car.out.met);
            CHECK(t > 0.0f);
            CHECK(t < previous * 0.85f);
            if (gas < 0.5f) CHECK(car.lowest < kIdle); // bogs, but
            CHECK(car.lowest > 0.8f * kIdle);          // not near stalling
            previous = t;
        }
    }
}

TEST(a_few_revs_before_letting_go_are_enough) {
    for (const float dt : kRates) {
        for (const float revs : {1150.0f, 1500.0f, 3000.0f}) {
            Car car;
            car.dt = dt;
            car.rpm = revs;
            car.drop(6.0f);
            std::printf("    no gas from %.0f rpm: up to %.2f m/s, lowest revs %.0f\n", revs, car.top, car.lowest);
            CHECK(!car.out.died);
            CHECK(car.top > 1.0f);
        }
    }
}

TEST(a_mere_touch_of_gas_still_stalls) {
    for (const float dt : kRates) {
        for (const float gas : {0.03f, 0.08f}) {
            Car car;
            car.dt = dt;
            car.throttle = gas;
            car.drop(4.0f);
            CHECK(car.out.died);
        }
    }
}

// Recorded: reversing at 1.3 m/s, clutch let out without gas; and at 1.85 m/s, lifting off with the clutch out.
TEST(rolling_car_does_not_stall_without_gas) {
    for (const float dt : kRates) {
        for (const float ratio : {11.23f, 6.44f}) {
            Car car;
            car.dt = dt;
            car.ratio = ratio;
            car.speed = 1.3f;
            for (float t = 0.0f; t < 6.0f; t += dt) {
                car.step(std::min(1.0f, 0.15f + t / 0.1f));
                CHECK(!car.out.died);
                CHECK(car.out.engagement < 0.6f || !car.out.active); // and no jump
            }
            CHECK(car.speed > 1.2f);

            Car lifted;
            lifted.dt = dt;
            lifted.ratio = ratio;
            lifted.throttle = 0.7f;
            for (float t = 0.0f; t < 5.0f && lifted.speed < 1.5f; t += dt) lifted.step(1.0f);
            lifted.throttle = 0.0f;
            for (float t = 0.0f; t < 6.0f; t += dt) {
                lifted.step(1.0f);
                CHECK(!lifted.out.died);
            }
            CHECK(lifted.speed > 1.2f);
            lifted.brake = 4.0f; // to a stop in gear: that does stall
            for (float t = 0.0f; t < 3.0f && !lifted.out.died; t += dt) lifted.step(1.0f);
            CHECK(lifted.out.died);
        }
    }
}

TEST(gas_just_after_letting_go_saves_it) {
    Car car;
    CHECK(car.drop(0.15f) < 0.0f);
    car.throttle = 0.3f;
    for (int i = 0; i < 700 && !car.out.met && !car.out.died; ++i) car.step(1.0f);
    CHECK(car.out.met);
}

TEST(light_gas_can_stall_without_the_help) {
    Car car;
    car.config.assist = false;
    car.throttle = 0.1f;
    car.drop(3.0f);
    CHECK(car.out.died);
}

TEST(revving_first_launches_harder_at_the_same_gas) {
    Car idle, revved;
    idle.throttle = revved.throttle = 0.5f;
    revved.rpm = 4000.0f;
    for (int i = 0; i < 70; ++i) {
        idle.step(1.0f);
        revved.step(1.0f);
    }
    CHECK(revved.speed > idle.speed * 1.5f);
}

TEST(clutch_held_at_the_bite_creeps_without_gas) {
    Car car;
    for (float t = 0.0f; t < 6.0f; t += car.dt) car.step(t < 5.0f ? 0.3f : 1.0f); // held where it bites, then let go
    CHECK(!car.out.died);
    CHECK(car.top > 1.5f);
}

TEST(clutch_back_in_saves_a_bogging_engine) {
    Car car;
    while (!car.out.active || car.out.rpm > 650.0f) car.step(1.0f);
    CHECK(!car.out.died);
    car.step(0.0f);
    CHECK(!car.out.active); // the free-revving engine takes over
    CHECK(!car.launch.active());
}

TEST(braking_to_a_stop_in_gear_stalls) {
    Car car;
    car.speed = 3.0f; // above idle: not this code's business
    car.rpm = car.wheels();
    car.step(1.0f);
    CHECK(!car.out.active);
    car.brake = 5.0f;
    for (int i = 0; i < 200 && !car.out.died; ++i) car.step(1.0f);
    CHECK(car.out.died);
}

TEST(rolling_against_the_gear_loads_the_engine_fully) {
    LaunchEngine launch;
    LaunchOutput out;
    for (int i = 0; i < 200 && !out.died; ++i)
        out = launch.update({1.0f, 0.0f, kIdle, 2000.0f, kIdle, kMax, -10.5f, kPeak, 0.007f, true}, {});
    CHECK(out.died);
}

TEST(gas_in_reverse_while_rolling_forwards_pulls_the_car_back) {
    LaunchEngine launch;
    for (int i = 0; i < 300; ++i) {
        const auto out = launch.update({std::min(1.0f, 0.2f + 0.07f * static_cast<float>(i)), 0.4f, kIdle, 700.0f, kIdle,
                                        kMax, 110.0f, kPeak, 0.007f, true}, {});
        CHECK(out.active);
        CHECK(!out.died);
        if (i > 100) CHECK(out.engagement > 0.2f);
    }
}

TEST(without_stalling_the_engine_hangs_on) {
    Car car;
    car.config.stalling = false;
    car.drop(1.0f);
    CHECK(!car.out.died);
    CHECK(car.lowest > 400.0f);
}

TEST(launch_survives_bad_numbers) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    LaunchEngine launch;
    CHECK(!launch.update({nan, 0.0f, kIdle, 0.0f, kIdle, kMax, 0.0f, kPeak, 0.007f}, {}).active);
    CHECK(!launch.update({1.0f, 0.0f, kIdle, 0.0f, kIdle, kMax, 0.0f, 0.0f, 0.007f}, {}).active);
    CHECK(!launch.update({1.0f, 0.0f, kIdle, 0.0f, 0.0f, kMax, 0.0f, kPeak, 0.007f}, {}).active);
    for (const float dt : {0.0f, -1.0f}) {
        const auto out = launch.update({1.0f, 0.5f, kIdle, 0.0f, kIdle, kMax, 100.0f, kPeak, dt}, {});
        CHECK(out.active);
        CHECK(std::isfinite(out.engagement));
        CHECK(out.engagement >= 0.0f);
    }
}

TEST(launch_assist_decides_whether_a_dropped_clutch_with_gas_stalls) {
    const auto dies = [](bool assist) {
        trans::LaunchEngine engine;
        trans::LaunchConfig config;
        config.assist = assist;
        trans::LaunchInput in;
        in.engagement = 1.0f;
        in.throttle = 0.4f;
        in.engine_rpm = 900.0f;
        in.idle_rpm = 850.0f;
        in.max_rpm = 5200.0f;
        in.engine_torque = 150.0f;
        in.peak_torque = 386.0f;
        in.dt = 1.0f / 120.0f;
        for (int i = 0; i < 240; ++i) {
            const auto out = engine.update(in, config);
            if (out.died) return true;
            if (!out.active) return false;
            in.wheel_rpm += out.engagement * 4.0f; // the car picks up speed
        }
        return false;
    };
    CHECK(dies(false));
    CHECK(!dies(true));
}
