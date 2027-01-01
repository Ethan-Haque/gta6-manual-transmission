#include "test.hpp"

#include "trans/car_feel.hpp"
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

namespace {
// Recorded on the drag strip: a strong SUV with a very short first gear, its clutch dropped without gas in Hardcore. The
// game's clutch then snaps the tyres onto its own idling engine in every third step, which looked like a car that had got
// going: it idled along instead of stalling. Seconds until it died, negative: never.
float drop_the_suv(float lurch, float dt, float& top) {
    constexpr float idle = 850.0f, peak = 840.0f, radius = 0.395f, ratio = 23.119f, mass = 2200.0f, grip = 12.5f;
    LaunchEngine launch;
    LaunchConfig config;
    config.inertia = 0.2f * car_feel(Kind::Luxury, peak, 6400.0f).inertia;
    config.assist = false;
    config.lurch = lurch;
    float speed = 0.0f, rpm = idle;
    top = 0.0f;
    float given = 0.0f;
    int step = 0;
    for (float t = 0.0f; t < 3.0f; t += dt) {
        const float road = speed / radius * ratio * 9.5493f;
        const float wheels = given > 1.0f && ++step % 3 == 0 ? std::max(road, idle) : road;
        const auto out = launch.update({std::min(1.0f, 0.15f + t / 0.15f), 0.0f, rpm, wheels, idle, 6400.0f, -8.5f, peak, dt,
            false, road, wheels}, config);
        given = out.engagement;
        if (out.died) return t;
        rpm = out.active ? std::max(out.rpm, idle) : std::max(wheels, idle);
        const float push = out.active && rpm > wheels ? out.engagement * 0.85f * peak * ratio / radius / mass : 0.0f;
        speed = std::max(0.0f, speed + (std::min(push, grip) - 0.15f) * dt);
        top = std::max(top, speed);
    }
    return -1.0f;
}
} // namespace

// With gas the tyres spinning up to the engine end the lurch, long before the car itself is that fast. Recorded in reverse:
// waiting for the car shook it to and fro at the full force of the clutch until the engine died.
TEST(spinning_wheels_end_the_lurch_with_gas) {
    for (const float dt : kRates) {
        LaunchEngine launch;
        LaunchConfig config;
        config.inertia = 0.2f * car_feel(Kind::Luxury, 840.0f, 6400.0f).inertia;
        config.assist = false;
        config.lurch = 3.5f;
        LaunchOutput out{};
        float rpm = 850.0f, wheels = 0.0f, over = -1.0f;
        for (float t = 0.0f; t < 1.0f && over < 0.0f; t += dt) {
            out = launch.update({std::min(1.0f, 0.15f + t / 0.15f), 1.0f, rpm, wheels, 850.0f, 6400.0f, 700.0f, 840.0f, dt,
                false, 0.1f * wheels, wheels}, config); // the car itself hardly moves yet
            CHECK(!out.died);
            if (out.met) over = t;
            rpm = std::max(out.rpm, 850.0f);
            if (t > 0.1f) wheels = std::min(wheels + 25000.0f * dt, rpm); // the tyres let go
        }
        CHECK(over > 0.0f);
        CHECK(over < 0.4f);
    }
}

TEST(a_harder_lurch_does_not_save_the_engine) {
    for (const float dt : {1.0f / 45.0f, 1.0f / 140.0f}) {
        for (const float lurch : {1.0f, 1.5f, 3.5f, 5.0f}) {
            float top = 0.0f;
            const float t = drop_the_suv(lurch, dt, top);
            std::printf("    lurch %.1f: died after %.2f s, %.2f m/s\n", lurch, t, top);
            CHECK(t > 0.1f);
            CHECK(t < 0.8f);
            CHECK(top < 2.2f);
        }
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

TEST(a_quarter_of_the_gas_bogs_without_the_help_but_does_not_stall) {
    for (const float dt : kRates) {
        Car car;
        car.dt = dt;
        car.config.assist = false;
        car.config.lurch = 2.0f;
        car.config.inertia = 0.2f;
        car.throttle = 0.19f; // what the game made of a quarter
        car.drop(4.0f);
        std::printf("    down to %.0f rpm, %.1f m/s\n", car.lowest, car.speed);
        CHECK(!car.out.died);
        CHECK(car.lowest < 0.8f * kIdle);
        CHECK(car.speed > 2.0f);
    }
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
    const auto dies = [](bool assist, float gas) {
        trans::LaunchEngine engine;
        trans::LaunchConfig config;
        config.assist = assist;
        trans::LaunchInput in;
        in.engagement = 1.0f;
        in.throttle = gas;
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
    CHECK(dies(false, 0.09f)); // too little gas
    CHECK(!dies(false, 0.4f)); // it only bogs
    CHECK(!dies(true, 0.4f));
}

namespace {
// The recorded semi: 650 to 2200 rpm, 1850 Nm, about 13 t. With the clutch dropped at full revs and full gas the game's
// engine made 7 to 27 % of that (`share`). Seconds until the wheels turned with the engine, negative if it died or neither happened.
float truck_launch(float inertia, float ratio, float gas, float share, float dt) {
    constexpr float idle = 650.0f, max = 2200.0f, peak = 1850.0f, radius = 0.6f, mass = 13000.0f;
    LaunchEngine launch;
    LaunchConfig config;
    config.inertia = inertia;
    config.assist = false; // Hardcore
    config.lurch = 3.5f;
    float rpm = gas > 0.0f ? 2150.0f : idle, speed = 0.0f;
    for (float t = 0.0f; t < 4.0f; t += dt) {
        const float wheels = speed / radius * ratio * 9.5493f;
        const float torque = gas > 0.0f ? gas * share * peak : -50.0f;
        const auto out = launch.update({std::min(1.0f, 0.15f + t / 0.1f), gas, rpm, wheels, idle, max, torque, peak, dt, false}, config);
        if (out.died) return -1.0f;
        if (out.met) return t;
        rpm = std::max(out.rpm, idle);
        const float drive = out.engagement * 0.85f * peak * (rpm > wheels ? 1.0f : -1.0f);
        speed = std::max(0.0f, speed + (std::clamp(drive * ratio / radius, -70000.0f, 70000.0f) / mass - 0.1f) * dt); // the tyres' grip
    }
    return -1.0f;
}
} // namespace

TEST(a_truck_pulls_away_on_gas_and_still_stalls_without) {
    const float hardcore = 0.2f * car_feel(Kind::Truck, 1850.0f, 2200.0f).inertia, easy = 0.4f * car_feel(Kind::Truck, 1850.0f, 2200.0f).inertia;
    for (const float dt : kRates) {
        for (const float inertia : {hardcore, easy}) {
            for (const float ratio : {13.81f, 22.0f}) { // first and reverse
                for (const float share : {0.07f, 0.27f, 0.85f}) {
                    const float t = truck_launch(inertia, ratio, 1.0f, share, dt);
                    std::printf("    %.1f kg m2, ratio %.0f, %.0f %% torque: %.2f s\n", inertia, ratio, share * 100.0f, t);
                    CHECK(t > 0.0f);
                }
                CHECK(truck_launch(inertia, ratio, 0.0f, 0.0f, dt) < 0.0f);
            }
        }
    }
}

TEST(without_help_a_car_that_got_going_is_not_doomed) {
    for (const float dt : kRates) {
        Car car;
        car.dt = dt;
        car.config.assist = false;
        car.throttle = 1.0f;
        car.rpm = 4500.0f;
        const float t = car.drop(3.0f);
        CHECK(t > 0.0f);
        CHECK(car.out.met);
    }
}

namespace {
// Recorded: the tyres of the semi spin up to the engine at 0.7 m/s, then grip again. Revs right after that, or 0 if the
// launch was over while they span.
float revs_after_wheelspin(float inertia, float dt) {
    LaunchEngine launch;
    LaunchConfig config;
    config.inertia = inertia;
    config.assist = false;
    LaunchOutput out{};
    float rpm = 2150.0f;
    for (float t = 0.0f; t < 0.35f; t += dt) {
        const bool spins = t > 0.1f && t < 0.3f;
        const float road = 180.0f, wheels = spins ? std::min(2100.0f, 180.0f + (t - 0.1f) * 20000.0f) : road;
        out = launch.update({1.0f, 1.0f, rpm, wheels, 650.0f, 2200.0f, 1000.0f, 1850.0f, dt, false, road}, config);
        if (out.met) return 0.0f;
        rpm = std::max(out.rpm, 650.0f);
    }
    return out.rpm;
}
} // namespace

TEST(spinning_wheels_do_not_eat_a_heavy_flywheel) {
    for (const float dt : kRates) {
        const float revs = revs_after_wheelspin(2.5f, dt);
        std::printf("    %.0f rpm once the tyres grip\n", revs);
        CHECK(revs > 1300.0f);
        CHECK_NEAR(revs_after_wheelspin(0.2f, dt), 0.0f, 1e-6f); // cars: over at once, as before
    }
}

// Recorded on Hardcore: at a third of the gas the clutch pushed 2.5 times as hard as the game's can, and the tyres span.
TEST(a_truck_on_light_gas_pulls_away_without_spinning) {
    const float inertia = 0.2f * car_feel(Kind::Truck, 1850.0f, 2200.0f).inertia;
    for (const float dt : kRates) {
        for (const float gas : {0.2f, 0.35f, 0.7f, 1.0f}) {
            LaunchEngine launch;
            LaunchConfig config;
            config.inertia = inertia;
            config.assist = false;
            config.lurch = 3.5f;
            float rpm = 800.0f, speed = 0.0f, most = 0.0f, t = 0.0f;
            LaunchOutput out{};
            for (; t < 8.0f && !out.met && !out.died; t += dt) {
                const float wheels = speed / 0.6f * 13.81f * 9.5493f;
                out = launch.update({std::min(1.0f, 0.2f + t / 0.1f), gas, rpm, wheels, 650.0f, 2200.0f, 0.3f * gas * 1850.0f, 1850.0f,
                    dt, false, wheels}, config);
                rpm = std::max(out.rpm, 650.0f);
                if (!out.active) break;
                most = std::max(most, out.engagement);
                speed = std::max(0.0f, speed + (out.engagement * 0.85f * 1850.0f * 13.81f / 0.6f / 13000.0f * (rpm > wheels ? 1.0f : -1.0f) - 0.1f) * dt);
            }
            std::printf("    gas %.2f: %s after %.2f s, clutch at most %.2f\n", gas, out.met ? "together" : "not", t, most);
            CHECK(out.met);
            CHECK(most < 1.54f); // what held without spinning in the recording
            if (gas < 0.4f) CHECK(most < 0.9f);
        }
    }
}

TEST(a_truck_survives_short_lifts_but_not_no_gas) {
    for (const float dt : kRates) {
        for (const bool blips : {true, false}) {
            LaunchEngine launch;
            LaunchConfig config;
            config.inertia = 0.2f * car_feel(Kind::Truck, 1850.0f, 2200.0f).inertia;
            config.assist = false;
            config.lurch = 3.5f;
            float rpm = 900.0f, speed = 0.0f, most = 0.0f;
            LaunchOutput out{};
            for (float t = 0.0f; t < 6.0f && !out.met && !out.died; t += dt) {
                const float gas = blips && std::fmod(t, 0.35f) < 0.2f ? 1.0f : 0.0f; // as recorded
                const float wheels = speed / 0.6f * 13.81f * 9.5493f;
                out = launch.update({std::min(1.0f, 0.2f + t / 0.1f), gas, rpm, wheels, 650.0f, 2200.0f, gas > 0.0f ? 1100.0f : -30.0f,
                    1850.0f, dt, false, wheels}, config);
                rpm = std::max(out.rpm, 650.0f);
                most = std::max(most, out.engagement);
                speed = std::max(0.0f, speed + (out.engagement * 0.85f * 1850.0f * 13.81f / 0.6f / 13000.0f * (rpm > wheels ? 1.0f : -1.0f) - 0.1f) * dt);
            }
            CHECK(most < 1.54f);
            CHECK_EQ(out.died, !blips);
        }
    }
}

namespace {
// The same car rolling backwards in first. Its driven wheels have a speed of their own: the tyres let go.
struct Backwards {
    float dt{1.0f / 140.0f};
    float body{-5.0f}, tyre{-5.0f}; // m/s
    float rpm{4500.0f}, throttle{1.0f};
    LaunchEngine launch;
    LaunchConfig config{0.15f, 0.2f, true, false, 0.06f, 3.5f}; // Hardcore
    LaunchOutput out{};

    [[nodiscard]] static float revs(float speed) { return speed / kRadius * 11.23f * 9.5493f; }

    void step(float pedal) {
        const float curve = 0.67f + 0.33f * std::min(1.0f, (rpm - kIdle) / 1500.0f);
        const float torque = -10.5f + throttle * (curve * kPeak + 10.5f);
        const float driven = revs(tyre), road = std::fabs(revs(body));
        const float wheels = std::fabs(driven) > road ? driven : road; // as the hook does: the game's own is never negative
        out = launch.update({pedal, throttle, rpm, std::fabs(wheels), kIdle, kMax, torque, kPeak, dt, body < -0.2f, road, driven}, config);
        if (!out.active) return;
        rpm = std::max(out.rpm, kIdle);
        constexpr int kParts = 50;
        const float h = dt / kParts;
        for (int i = 0; i < kParts; ++i) {
            const float gap = std::clamp((rpm - revs(tyre)) / 20.0f, -1.0f, 1.0f);
            const float drive = out.engagement * 0.85f * kPeak * 11.23f / kRadius * gap;
            const float grip = 7000.0f * std::clamp((tyre - body) / 0.5f, -1.0f, 1.0f);
            tyre += (drive - grip) / 60.0f * h; // two wheels
            body += grip / kMass * h;
        }
    }
};
}

// Reported: rolling backwards, the clutch dropped in first only revved the engine up.
TEST(clutch_dropped_while_rolling_backwards_spins_the_wheels_forwards) {
    for (const float dt : kRates) {
        for (const bool assist : {false, true}) {
            Backwards car;
            car.dt = dt;
            car.config.assist = assist;
            float spin = -5.0f, hardest = 0.0f, t = 0.0f;
            for (; t < 5.0f && !car.out.died && !car.out.met; t += dt) {
                car.step(std::min(1.0f, 0.15f + t / 0.1f));
                if (car.body < -1.0f) spin = std::max(spin, car.tyre);
                if (t > 0.4f) hardest = std::max(hardest, car.out.engagement); // the wheels have caught the engine by then
            }
            std::printf("    assist %d: %.2f s, wheels up to %.1f m/s while rolling back, clutch then %.2f, %.0f rpm at the end%s\n", assist, t,
                spin, hardest, car.rpm, car.out.died ? ", died" : "");
            CHECK(!car.out.died);
            CHECK(car.out.met);
            CHECK(spin > 1.0f);
            CHECK(hardest < 1.4f);  // the engine drives them: it is not dying against them any more
            CHECK(car.rpm < 0.95f * kMax); // and is not stuck at the limiter
            CHECK(car.body > -0.3f);  // the car has come round
        }
    }
}

TEST(clutch_dropped_while_rolling_backwards_without_gas_stalls) {
    for (const float dt : kRates) {
        Backwards car;
        car.dt = dt;
        car.throttle = 0.0f;
        car.rpm = kIdle;
        for (float t = 0.0f; t < 3.0f && !car.out.died; t += dt) car.step(std::min(1.0f, 0.15f + t / 0.1f));
        CHECK(car.out.died);
    }
}

TEST(tyres_that_grip_while_rolling_backwards_do_not_end_the_launch) {
    LaunchEngine launch;
    for (int i = 0; i < 100; ++i) {
        const float driven = i < 60 ? std::min(3000.0f, -1400.0f + 200.0f * static_cast<float>(i)) : 1500.0f;
        const auto out = launch.update({1.0f, 1.0f, 3000.0f, std::fabs(driven), kIdle, kMax, 380.0f, kPeak, 0.007f, true, 1400.0f, driven}, {});
        CHECK(out.active);
        CHECK(!out.met);
        CHECK(!out.died);
    }
}

namespace {
// A car on a slope that the game drives while the launch engine is not in charge. The game never lets its engine below idle:
// as the wheels get there, its clutch pushes with all it has for one step (recorded: 10600 Nm).
struct Hill {
    float idle{1000.0f}, max{8700.0f}, peak{624.0f}, radius{0.348f}, mass{1700.0f}, ratio{17.85f}; // recorded on 18 %
    float drag{8.0f};                                                                            // of the engine, Nm
    float slope{}, throttle{}, brake{};
    float dt{1.0f / 140.0f};
    float speed{}, rpm{1000.0f}, seconds{};
    float hardest{}; // clutch engagement since the gas was let go
    int switches{};  // between the two engines
    LaunchEngine launch;
    LaunchConfig config{0.15f, 0.2f, true, false, 0.06f, 3.5f}; // Hardcore
    LaunchOutput out{};
    float creep{1.0f};
    float mercy{1.0f};
    float made{};    // by the game's engine with gas, where recorded; 0: from the throttle

    [[nodiscard]] float wheels() const { return speed / radius * ratio * 9.5493f; }

    void step(float pedal = 1.0f) {
        const bool before = out.active;
        const float torque = made > 0.0f && throttle > 0.0f ? made : -drag + throttle * (0.7f * peak + drag);
        const float turns = wheels();
        out = launch.update({pedal, throttle, rpm, turns, idle, max, torque, peak, dt, false, turns, turns, mercy, creep}, config);
        switches += before != out.active;
        float drive;
        if (out.active) {
            rpm = std::max(out.rpm, idle);
            drive = out.engagement * 0.85f * peak * (rpm > turns ? 1.0f : rpm < turns ? -1.0f : out.rpm < idle ? 1.0f : 0.0f);
            if (throttle <= 0.0f) hardest = std::max(hardest, out.engagement);
        } else if (pedal < 0.5f) {
            rpm = idle;
            drive = 0.0f;
        } else {
            rpm = std::max(turns, idle);
            drive = turns < 1.005f * idle ? 0.95f * peak : torque;
        }
        speed += (drive * ratio / radius / mass - 9.81f * slope - 0.1f - brake) * dt;
        speed = std::max(speed, 0.0f);
        seconds += dt;
    }

    // Pulls away with gas until the wheels turn at this many times idle, then lifts off.
    void pull_away(float until = 1.4f) {
        rpm = 2.0f * idle;
        throttle = 0.6f;
        for (float t = 0.0f; t < 8.0f && (wheels() < until * idle || out.active); t += dt) step(std::min(1.0f, 0.15f + t / 0.2f));
        CHECK(!out.died);
        CHECK(wheels() >= until * idle);
        throttle = seconds = hardest = 0.0f;
        switches = 0;
    }
    // Seconds until it died, negative if it did not.
    float idle_along(float time) {
        for (seconds = 0.0f; seconds < time;) {
            step();
            if (out.died) return seconds;
        }
        return -1.0f;
    }
};

Hill reference_car() {
    Hill car;
    car.idle = kIdle; car.max = kMax; car.peak = kPeak; car.radius = kRadius; car.mass = kMass; car.ratio = 11.23f; car.drag = 10.5f;
    return car;
}
} // namespace

// Reported: up a hill in first, off the gas, it climbed on for ever.
TEST(idling_up_a_steep_hill_drags_the_engine_down_until_it_dies) {
    for (const float dt : kRates) {
        Hill car;
        car.dt = dt;
        car.slope = 0.178f;
        car.pull_away();
        while (car.wheels() > car.idle * 1.04f && car.seconds < 5.0f) car.step();
        const float t = car.idle_along(12.0f);
        std::printf("    18 %%: died %.2f s after reaching idle, clutch at most %.2f\n", t, car.hardest);
        CHECK(car.out.died);
        CHECK(t > 0.8f);
        CHECK(t < 4.0f);
        CHECK(car.hardest < 0.3f); // no lurch
    }
}

TEST(idling_along_on_the_flat_or_a_gentle_slope_goes_on) {
    for (const float dt : kRates) {
        for (const float slope : {0.0f, 0.08f}) {
            Hill car;
            car.dt = dt;
            car.slope = slope;
            car.pull_away();
            const float t = car.idle_along(20.0f);
            std::printf("    %.0f %%: %.0f rpm, %d switches\n", slope * 100.0f, car.wheels(), car.switches);
            CHECK(t < 0.0f);
            CHECK(car.wheels() > 0.85f * car.idle);
            CHECK(car.switches <= 2);
        }
        Hill reference = reference_car();
        reference.dt = dt;
        reference.pull_away();
        CHECK(reference.idle_along(20.0f) < 0.0f);

        Hill semi;
        semi.dt = dt;
        semi.idle = 650.0f; semi.max = 2200.0f; semi.peak = 1850.0f; semi.radius = 0.6f; semi.mass = 13000.0f; semi.ratio = 13.81f; semi.drag = 50.0f;
        semi.config.inertia = 0.2f * car_feel(Kind::Truck, 1850.0f, 2200.0f).inertia;
        semi.pull_away();
        CHECK(semi.idle_along(30.0f) < 0.0f);
        std::printf("    others: %.0f of 850, semi %.0f of 650 rpm\n", reference.wheels(), semi.wheels());
    }
}

TEST(a_high_gear_lugs_to_death_on_the_flat) {
    for (const float dt : kRates) {
        Hill car = reference_car();
        car.dt = dt;
        car.ratio = 2.6f;
        car.drag = 20.0f;
        car.speed = 1.3f * kIdle / 9.5493f / car.ratio * kRadius;
        car.rpm = car.wheels();
        const float t = car.idle_along(120.0f);
        std::printf("    died after %.1f s\n", t);
        CHECK(t > 0.0f);
    }
}

TEST(gas_or_the_clutch_saves_a_lugging_engine) {
    for (const float dt : kRates) {
        for (const bool gas : {true, false}) {
            Hill car;
            car.dt = dt;
            car.slope = 0.178f;
            car.pull_away();
            while (car.wheels() > 0.75f * car.idle && car.seconds < 12.0f && !car.out.died) car.step();
            CHECK(!car.out.died);
            CHECK(car.wheels() <= 0.75f * car.idle);
            if (gas) car.throttle = 0.5f;
            for (float t = 0.0f; t < 1.5f; t += dt) {
                car.step(gas ? 1.0f : 0.0f);
                CHECK(!car.out.died);
            }
            if (gas) CHECK(car.wheels() > car.idle);
        }
    }
}

TEST(launch_assist_keeps_idling_up_the_hill) {
    for (const float dt : kRates) {
        Hill car;
        car.dt = dt;
        car.slope = 0.178f;
        car.config.assist = true;
        car.pull_away();
        CHECK(car.idle_along(12.0f) < 0.0f);
    }
}

namespace {
// Recorded: a light classic that rolled along at 8.5 km/h in first.
Hill classic(float dt, bool assist) {
    Hill car;
    car.dt = dt;
    car.idle = 800.0f; car.max = 7100.0f; car.peak = 362.0f; car.radius = 0.297f; car.mass = 1100.0f; car.ratio = 10.45f; car.drag = 5.0f;
    car.config = {0.15f, 0.25f, true, assist, 0.06f, 2.0f};
    car.creep = creep_share(6.0f / 3.6f / car.radius * car.ratio * 9.5493f, car.idle);
    return car;
}
} // namespace

// Recorded: at a steady gas these two pulled away roughly or died, as the controller's own shaking moved the trigger. Here the gas is what the
// finger held, once steady and once dipping for a moment, which must not count as a clutch dropped without gas.
TEST(light_gas_pulls_away_smoothly_and_a_dip_in_it_does_not_stall) {
    struct Start { bool sports; float gas, made; };
    for (const Start start : {Start{false, 0.19f, 10.0f}, {false, 0.36f, 33.0f}, {true, 0.13f, 15.0f}, {true, 0.30f, 88.0f}}) {
        for (const float dt : kRates) {
            for (const float dip : {0.0f, 0.033f}) { // seconds
                Hill car = classic(dt, false);
                if (start.sports) {
                    car.idle = 1000.0f; car.max = 6850.0f; car.peak = 584.0f; car.radius = 0.3365f; car.mass = 1900.0f; car.ratio = 15.17f; car.drag = 8.0f;
                    car.creep = creep_share(6.0f / 3.6f / car.radius * car.ratio * 9.5493f, car.idle);
                }
                car.rpm = car.idle;
                car.made = start.made;
                float lowest = car.idle, hardest = 0.0f, before = 0.0f, t = 0.0f;
                for (; t < 4.0f && !car.out.died && car.wheels() < 1.1f * car.idle; t += dt) {
                    car.throttle = t > 0.25f && std::fmod(t, 0.25f) < dip ? 0.04f : start.gas;
                    car.step(std::min(1.0f, 0.15f + t / 0.1f));
                    if (car.out.active) lowest = std::min(lowest, car.out.rpm);
                    if (car.out.active) hardest = std::max(hardest, (car.speed - before) / dt); // not the hand-over to the game
                    before = car.speed;
                }
                std::printf("    %s, gas %.2f, dips %.3f s: %.2f s, down to %.0f of %.0f rpm, %.1f m/s2\n", start.sports ? "sports" : "drift",
                    start.gas, dip, t, lowest, car.idle, hardest);
                CHECK(!car.out.died);
                CHECK(car.wheels() >= 1.1f * car.idle);
                if (dip <= 0.0f) CHECK(hardest < 6.0f);
                else if (start.gas >= 0.3f) CHECK(hardest < 10.0f); // 11 to 14 when a dip counted as a dropped clutch
            }
        }
    }
    for (const float dt : kRates) { // and without gas it still dies
        Hill car = classic(dt, false);
        car.rpm = car.idle;
        for (float t = 0.0f; t < 2.0f && !car.out.died; t += dt) car.step(std::min(1.0f, 0.15f + t / 0.1f));
        CHECK(car.out.died);
    }
}

TEST(first_gear_creeps_slower_than_idle_without_stalling) {
    for (const float dt : kRates) {
        for (const bool assist : {false, true}) {
            for (const float slope : {0.0f, 0.03f}) {
                Hill car = classic(dt, assist);
                car.slope = slope;
                car.pull_away();
                CHECK(car.idle_along(30.0f) < 0.0f);
                const float kmh = car.speed * 3.6f;
                std::printf("    assist %d, %.0f %%: %.1f km/h, %.0f of %.0f rpm\n", assist, slope * 100.0f, kmh, car.out.rpm, car.out.rest_rpm);
                CHECK(kmh > 5.5f);
                CHECK(kmh < 6.5f);
                CHECK(car.out.rpm > 0.97f * car.out.rest_rpm || slope > 0.0f); // nothing to feel in the controller

                Hill gas = car;
                gas.throttle = 0.4f;
                float lowest = gas.out.rpm;
                for (float t = 0.0f; t < 2.0f; t += dt) {
                    gas.step();
                    if (gas.out.active) lowest = std::min(lowest, gas.out.rpm);
                    CHECK(!gas.out.died);
                }
                CHECK(lowest > 0.6f * gas.idle);
                CHECK(gas.wheels() > 1.2f * gas.idle);

                car.brake = 3.0f;
                CHECK(car.idle_along(8.0f) >= 0.0f);
            }
        }
    }
}

TEST(a_creeping_car_still_dies_on_a_steep_hill) {
    for (const float dt : kRates) {
        Hill car = classic(dt, false);
        car.slope = 0.178f;
        car.pull_away();
        CHECK(car.idle_along(12.0f) > 0.0f);
    }
}

TEST(creep_share_keeps_clear_of_a_stall) {
    CHECK_NEAR(creep_share(600.0f, 800.0f), 0.75f, 1e-6f);
    CHECK_NEAR(creep_share(100.0f, 800.0f), kSlowestCreep, 1e-6f);
    CHECK_NEAR(creep_share(900.0f, 800.0f), 1.0f, 1e-6f); // a short first gear is slow enough at idle
    CHECK_NEAR(creep_share(0.0f, 800.0f), 1.0f, 1e-6f);   // not known
    CHECK_NEAR(creep_share(std::numeric_limits<float>::quiet_NaN(), 800.0f), 1.0f, 1e-6f);
    CHECK_NEAR(creep_share(600.0f, 0.0f), 1.0f, 1e-6f);
}

// Recorded: 2 s at 7 km/h on half to three quarters of the gas. The game's light wheels jump past the engine in every other step, and
// the clutch then braked them with all it has: 884 Nm forwards, 5063 Nm back.
TEST(gas_does_not_brake_wheels_that_jump_past_the_engine) {
    for (const float dt : kRates) {
        LaunchEngine launch;
        const LaunchConfig config{0.15f, 0.21f, true, false, 0.06f, 2.0f};
        const float road = 690.0f;
        float rpm = 890.0f, push = 0.0f;
        int steps = 0;
        for (float t = 0.0f; t < 1.0f; t += dt, ++steps) {
            const float wheels = steps == 0 ? road : steps % 2 ? 925.0f : 820.0f;
            const auto out = launch.update({1.0f, 0.5f, rpm, wheels, 800.0f, 7100.0f, 49.0f, 362.0f, dt, false, road, wheels}, config);
            CHECK(out.active);
            CHECK(!out.died);
            const float torque = out.engagement * 0.85f * 362.0f * (rpm > wheels ? 1.0f : -1.0f); // as the game's clutch compares them
            CHECK(torque > -1.0f || wheels - rpm <= 0.005f * 800.0f); // that close they turn together
            push += torque;
            rpm = std::max(out.rpm, 800.0f);
        }
        std::printf("    %.0f Nm on average, %.0f rpm\n", push / static_cast<float>(steps), rpm);
        CHECK(push / static_cast<float>(steps) > 30.0f); // the engine makes at least 49, half the steps push
        CHECK(rpm < 2500.0f);                            // and does not run away
    }
}

// A slow engine under a car that rolls faster is still pulled up by it, gas or not.
TEST(a_rolling_car_still_pulls_up_a_slow_engine_with_gas) {
    for (const float dt : kRates) {
        LaunchEngine launch;
        float rpm = 450.0f;
        for (float t = 0.0f; t < 0.5f; t += dt) {
            const auto out = launch.update({1.0f, 0.15f, 800.0f, 705.0f, 800.0f, 7100.0f, 5.0f, 362.0f, dt, false, 700.0f, 705.0f},
                {0.15f, 0.21f, true, false, 0.06f, 2.0f});
            CHECK(!out.died);
            rpm = out.rpm;
        }
        CHECK(rpm > 690.0f);
    }
}

// Recorded in reverse: pulled away with gas, let go at 6.5 km/h, and the engine went from 821 to 343 rpm in 0.07 s as if the clutch had
// been dropped at a standstill.
TEST(lifting_off_just_below_idle_speed_does_not_stall_a_moving_car) {
    for (const float dt : kRates) {
        for (const float slowest : {0.6f, 0.83f}) { // of idle, at the road
            LaunchEngine launch;
            float rpm = 900.0f;
            for (float t = 0.0f; t < 2.0f; t += dt) {
                const float road = std::min(t / 0.7f, 1.0f) * slowest * 800.0f;
                const bool gas = t < 1.0f;
                const float wheels = t > 0.7f && t < 1.05f ? 804.0f : road; // on the game's idling engine
                const auto out = launch.update({std::min(1.0f, 0.2f + t / 0.1f), gas ? 0.4f : 0.0f, rpm, wheels, 800.0f, 7100.0f,
                    gas ? 40.0f : -5.0f, 362.0f, dt, false, road, wheels}, {0.15f, 0.21f, true, false, 0.06f, 2.0f});
                CHECK(!out.died);
                if (out.died) break;
                rpm = std::max(out.rpm, 800.0f);
            }
        }
    }
}

// A supercar whose idle is a tenth of its highest revs: just above idle it stalled at 1000 rpm, rolling in any gear.
TEST(a_supercar_rolls_on_at_idle_in_any_gear) {
    constexpr float idle = 850.0f, max = 8500.0f, peak = 575.0f, radius = 0.35f, mass = 1500.0f;
    for (const float dt : kRates) {
        for (const float ratio : {19.33f, 8.52f, 5.10f}) {
            LaunchEngine launch;
            LaunchConfig config;
            config.inertia = 0.23f;
            float speed = 1000.0f / 9.5493f / ratio * radius, rpm = 1000.0f;
            const auto step = [&](float brake) {
                const float wheels = speed / radius * ratio * 9.5493f;
                const auto out = launch.update({1.0f, 0.0f, rpm, wheels, idle, max, -15.0f, peak, dt, false, wheels, wheels}, config);
                rpm = std::max(out.active ? out.rpm : wheels, idle);
                const float drive = out.active ? out.engagement * 0.85f * peak * (rpm > wheels ? 1.0f : -1.0f) : -15.0f;
                speed = std::max(0.0f, speed + (drive * ratio / radius / mass - 0.15f - brake) * dt);
                return out.died;
            };
            bool died = false;
            for (float t = 0.0f; t < 5.0f; t += dt) died = died || step(0.0f);
            CHECK(!died);
            CHECK(speed > 0.5f * idle / 9.5493f / ratio * radius);
            float at = -1.0f;
            for (float t = 0.0f; t < 8.0f && at < 0.0f; t += dt) if (step(3.0f)) at = speed;
            std::printf("    ratio %.1f: braked, it died at %.2f m/s\n", ratio, at);
            CHECK(at >= 0.0f);
            CHECK(at < 1.0f);
        }
    }
}

// Recorded in second on a slight slope: the wheels spun at idle, the launch ended there, and the game's engine makes at idle just what
// such tyres eat. 800 to 866 rpm for 2 s at full gas.
TEST(full_gas_pulls_an_engine_away_from_idle_though_the_wheels_spin) {
    for (const float dt : kRates) {
        constexpr float kFutoIdle = 800.0f, kFutoPeak = 362.0f;
        LaunchEngine launch;
        float rpm = 888.0f, wheels = 560.0f, t = 0.0f;
        const float road = 450.0f;
        for (; t < 2.0f; t += dt) {
            const float gas = t < 0.2f ? 0.0f : t < 0.27f ? 0.5f : 1.0f; // as recorded: the clutch grips already when it comes
            const auto out = launch.update({1.0f, gas, rpm, wheels, kFutoIdle, 7100.0f, gas * 114.0f - 5.0f, kFutoPeak, dt, false, road, wheels},
                {0.15f, 0.25f, true, false, 0.06f, 2.0f});
            CHECK(!out.died);
            if (!out.active) break;
            rpm = out.rpm;
            const float tyres = 109.0f * std::clamp((wheels - road) / 100.0f, 0.0f, 1.0f);
            // The game's clutch takes the light wheels to its engine, which is never below idle, and no further.
            const float gap = std::max(rpm, kFutoIdle) - wheels;
            const float push = std::min(out.engagement * 0.85f * kFutoPeak, std::fabs(gap) * 0.05f / 9.5493f / dt + tyres);
            wheels = std::max(road, wheels + (std::copysign(push, gap) - tyres) / 0.05f * 9.5493f * dt);
        }
        std::printf("    handed over at %.0f rpm after %.2f s\n", wheels, t);
        CHECK(t < 1.0f);
        CHECK(wheels > 1.4f * kFutoIdle);
    }
}

namespace {
// Lets the clutch button go at a standstill, with the revs this gas gives. True if it pulls away.
bool gets_away(Hill car, int gear, float gas, bool assist, float dt) {
    static constexpr float kRatios[]{18.27f, 12.67f, 9.13f, 6.93f, 5.47f, 4.41f}; // of a supercar, as fitted
    car.dt = dt;
    car.idle = 1000.0f; car.max = 8500.0f; car.peak = 470.0f; car.radius = 0.34f; car.mass = 1500.0f;
    car.ratio = kRatios[gear - 1];
    car.config = {0.15f, 0.16f, true, assist, 0.06f, 2.0f};
    car.mercy = gear_mercy(gear, assist);
    car.throttle = gas;
    car.rpm = car.idle + 0.35f * gas * (car.max - car.idle);
    for (float t = 0.0f; t < 15.0f && !car.out.died; t += dt) {
        car.step(std::min(1.0f, 0.16f + 0.85f * t / 0.15f));
        if (car.out.met) return true;
    }
    return false;
}
} // namespace

TEST(the_taller_the_gear_the_harder_it_is_to_pull_away_in) {
    for (const float dt : kRates) {
        for (const bool assist : {false, true}) {
            for (const float gas : {0.15f, 0.35f, 0.6f, 1.0f}) CHECK(gets_away({}, 1, gas, assist, dt));
            if (!assist) CHECK(!gets_away({}, 2, 0.1f, assist, dt));
            for (const float gas : {0.35f, 0.6f, 1.0f}) CHECK(gets_away({}, 2, gas, assist, dt));
            for (const float gas : {0.15f, 0.25f, 0.4f}) CHECK(!gets_away({}, 3, gas, assist, dt));
            for (const float gas : {0.75f, 1.0f}) CHECK(gets_away({}, 3, gas, assist, dt)); // burning the clutch
            for (const int gear : {4, 5, 6})
                for (const float gas : {0.15f, 0.35f, 0.6f, 1.0f}) CHECK(!gets_away({}, gear, gas, assist, dt));
        }
    }
}

TEST(a_crawler_gear_does_not_count_as_first) {
    CHECK_NEAR(gear_mercy(2, false, true), 1.0f, 1e-6f);
    CHECK_NEAR(gear_mercy(3, false, true), gear_mercy(2, false), 1e-6f);
    CHECK_NEAR(gear_mercy(5, true, true), 0.0f, 1e-6f);
    CHECK_NEAR(gear_mercy(0, false), 1.0f, 1e-6f); // reverse
}

TEST(help_still_lets_a_tall_gear_roll_along_off_the_gas) {
    for (const float dt : kRates) {
        Hill car;
        car.dt = dt;
        car.config.assist = true;
        car.ratio = 7.0f;
        car.mercy = gear_mercy(4, true);
        car.speed = 1.3f * car.idle / 9.5493f / car.ratio * car.radius;
        car.rpm = car.wheels();
        CHECK(car.idle_along(10.0f) < 0.0f);
        car.throttle = 0.4f; // and gas takes it on from there
        for (float t = 0.0f; t < 3.0f; t += dt) car.step();
        CHECK(!car.out.died);
        CHECK(car.wheels() > 1.1f * car.idle);
    }
}
