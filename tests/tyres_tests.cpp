#include "test.hpp"

#include "trans/car_feel.hpp"
#include "trans/clutch.hpp"
#include "trans/downshift.hpp"
#include "trans/launch.hpp"
#include "trans/tyres.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace trans;

namespace {
constexpr float kRpm = 9.5493f;

// A car whose driven wheels have a speed of their own, as in the game: light, and held to the road by tyres that give all
// they have at about 20 % slip. The numbers are those of the cars on the drag strip.
struct Strip {
    float idle, max, peak, radius, mass, grip; // grip in m/s2
    float ratio;
    Kind kind{Kind::Luxury};
    float car{}, wheel{}; // m/s
    float rpm{};

    [[nodiscard]] float revs(float speed) const { return speed / radius * ratio * kRpm; }
    [[nodiscard]] float seen() const { return std::max(revs(car), revs(wheel)); } // as the hook does

    // `torque` that the clutch can pass between the engine and the wheels, and brakes on the engine's friction once joined.
    void step(float torque, float dt) {
        constexpr int kParts = 400;
        const float h = dt / kParts;
        const float turning = 25.0f + 0.02f * mass; // kg, of the wheels at their rim
        for (int i = 0; i < kParts; ++i) {
            const float gap = std::clamp((rpm - revs(wheel)) / 1.0f, -1.0f, 1.0f); // as hard however close the speeds are
            const float slip = (wheel - car) / std::max(car, 1.5f);
            const float tyre = grip * mass * std::clamp(slip / 0.2f, -1.0f, 1.0f);
            wheel = std::max(0.0f, wheel + (torque * ratio / radius * gap - tyre) / turning * h);
            car = std::max(0.0f, car + tyre / mass * h);
        }
    }
};

Strip suv(float ratio) { return {850.0f, 6400.0f, 1092.0f, 0.395f, 2200.0f, 19.0f, ratio}; }
Strip sedan(float ratio) { return {1200.0f, 4800.0f, 268.0f, 0.33f, 1600.0f, 5.9f, ratio, Kind::OldSedan}; }
constexpr float kFrames[]{1.0f / 60.0f, 1.0f / 140.0f};
} // namespace

TEST(tyre_grip_eases_off_beyond_the_limit_and_comes_back) {
    TyreGrip grip;
    float share = 1.0f;
    CHECK(grip.update(0.0f, 100.0f, 0.001f) > 0.4f);
    for (int i = 0; i < 10; ++i) share = grip.update(150.0f, 100.0f, 0.01f);
    CHECK(share < 0.2f);
    CHECK_NEAR(grip.update(400.0f, 100.0f, 0.01f), 0.0f, 1e-6f);
    for (int i = 0; i < 40; ++i) share = grip.update(0.0f, 100.0f, 0.01f);
    CHECK_NEAR(share, 1.0f, 1e-6f);
    CHECK_NEAR(grip.update(std::numeric_limits<float>::quiet_NaN(), 100.0f, 0.01f), 1.0f, 1e-6f);
    CHECK_NEAR(grip.update(50.0f, 0.0f, 0.01f), 1.0f, 1e-6f);
}

// Recorded: off the gas from 14.4 to 17.6 m/s, as the wheels were at the engine's speed before the car was.
TEST(a_missed_downshift_never_speeds_the_car_up) {
    for (const float dt : kFrames) {
        for (auto car : {suv(13.0f), sedan(9.5f)}) {
            const float start = 15.0f;
            car.car = car.wheel = start;
            car.rpm = 1900.0f;
            DownshiftEngine model;
            DownshiftConfig config;
            config.kick = 3.5f;
            config.time = 0.55f;
            float before = start, felt = 0.0f, hardest = 0.0f, gained = 0.0f, t = 0.0f;
            for (; t < 2.0f; t += dt) {
                const auto out = model.update({std::min(1.0f, 0.15f + t / 0.1f), 0.0f, car.rpm, car.seen(), car.idle, car.max, dt,
                    car.revs(car.car), car.revs(car.wheel)}, config);
                if (out.met) break;
                car.rpm = out.rpm;
                car.step(out.engagement * 0.85f * car.peak, dt);
                felt += ((before - car.car) / dt - felt) * std::min(1.0f, dt / 0.03f);
                hardest = std::max(hardest, felt);
                gained = std::max(gained, car.car - before);
                before = car.car;
            }
            std::printf("    %.0f Nm: %.2f s, %.1f to %.1f m/s, at most %.1f m/s2\n", car.peak, t, start, car.car, hardest);
            CHECK(t < 1.0f);
            CHECK(gained < 0.005f);
            CHECK(car.car < start - 0.5f);         // it costs something
            CHECK(hardest < 0.65f * car.grip);     // and is no emergency stop
            CHECK(hardest > 0.2f * car.grip);
        }
    }
}

namespace {
struct Pull { float slipped{-1.0f}, spun{}, lowest{1e9f}, hardest{}; bool died{}; };

// The clutch let out in first, with the revs and gas of the drag strip's scripts.
Pull pull_away(Strip car, float gas, float revs, bool assist, float dt) {
    LaunchEngine launch;
    LaunchConfig config;
    config.inertia = 0.3f * car_feel(car.kind, car.peak, car.max).inertia;
    config.assist = assist;
    config.lurch = 2.0f;
    car.rpm = revs;
    Pull out;
    float before = 0.0f;
    for (float t = 0.0f; t < 5.0f; t += dt) {
        const auto now = launch.update({std::min(1.0f, 0.15f + t / 0.15f), gas, car.rpm, car.seen(), car.idle, car.max,
            (0.65f * gas - 0.03f) * car.peak, car.peak, dt, false, car.revs(car.car), car.revs(car.wheel)}, config);
        if (now.met) { out.slipped = t; break; }
        if (now.died) { out.died = true; break; }
        if (now.active) out.lowest = std::min(out.lowest, now.rpm);
        if (now.active) car.rpm = std::max(now.rpm, car.idle) + 2.0f; // turning alike, the game's clutch holds and goes on pushing
        car.step(now.engagement * 0.85f * car.peak, dt);
        if (car.wheel - car.car > 1.0f) out.spun += dt;
        out.hardest = std::max(out.hardest, (car.car - before) / dt);
        before = car.car;
    }
    return out;
}
} // namespace

// Recorded: at half gas every car had its wheels at the engine's speed 0.1 s after the clutch bit, and its revs near idle after that.
TEST(half_gas_slips_the_clutch_until_the_car_has_got_going) {
    for (const float dt : kFrames) {
        for (const bool assist : {true, false}) {
            for (const auto& car : {suv(23.1f), sedan(14.0f)}) {
                const auto p = pull_away(car, 0.5f, 0.45f * car.max, assist, dt);
                std::printf("    %.0f Nm, assist %d: slipped %.2f s, spun %.2f s, lowest %.0f rpm, at most %.1f m/s2%s\n", car.peak, assist,
                    p.slipped, p.spun, p.lowest, p.hardest, p.died ? ", died" : "");
                CHECK(!p.died);
                CHECK(p.slipped > 0.2f && p.slipped < 2.2f);
                CHECK(p.spun < 0.2f);
                CHECK(p.lowest > (assist ? 0.85f : 0.6f) * car.idle); // without help it bogs
            }
        }
    }
}

// The lightest flywheels, in their real gears: easy to bog, but never dead with a foot on the gas.
TEST(every_kind_of_car_pulls_away_on_a_quarter_of_the_gas) {
    const Strip fleet[]{
        {1000.0f, 13750.0f, 55.0f, 0.32f, 270.0f, 13.0f, 17.56f, Kind::Superbike},
        {1200.0f, 9000.0f, 40.0f, 0.32f, 210.0f, 10.0f, 18.0f, Kind::DirtBike},
        {900.0f, 6000.0f, 110.0f, 0.32f, 380.0f, 10.0f, 11.0f, Kind::Cruiser},
        {850.0f, 8500.0f, 475.0f, 0.348f, 1500.0f, 19.5f, 0.8f * 19.91f, Kind::Supercar},
        {800.0f, 7100.0f, 147.0f, 0.297f, 1050.0f, 9.0f, 0.8f * 15.02f, Kind::LightClassic},
        {750.0f, 5250.0f, 457.0f, 0.363f, 1700.0f, 7.5f, 8.22f, Kind::OldMuscle},
        {1200.0f, 4800.0f, 268.0f, 0.318f, 1600.0f, 5.9f, 0.8f * 13.73f, Kind::OldSedan},
        {800.0f, 6900.0f, 405.0f, 0.48f, 2600.0f, 13.0f, 0.8f * 28.89f, Kind::Luxury}};
    for (const float dt : kFrames)
        for (const auto& car : fleet)
            for (const bool assist : {true, false})
                for (const float gas : {0.25f, 0.5f, 0.8f}) {
                    const auto p = pull_away(car, gas, car.idle, assist, dt);
                    if (dt > 0.01f) std::printf("    %-18s assist %d, gas %.2f: slipped %.2f s, lowest %.0f of %.0f rpm%s\n", character(car.kind).name, assist, gas,
                        p.slipped, p.lowest, car.idle, p.died ? ", died" : "");
                    CHECK(!p.died);
                }
}

TEST(full_gas_still_spins_the_tyres_of_a_strong_car) {
    for (const float dt : kFrames) {
        const auto p = pull_away(suv(23.1f), 1.0f, 5000.0f, true, dt);
        CHECK(!p.died);
        CHECK(p.slipped >= 0.0f && p.slipped < 0.6f); // the wheels are at the engine's speed, the rest is the game's
    }
}

// Recorded: 270 kg of bike were thrown to the speed at which the engine idles, and it ran on.
TEST(a_bike_whose_clutch_is_dropped_without_gas_stalls_too) {
    for (const float dt : kFrames) {
        for (const bool assist : {true, false}) {
            const auto p = pull_away({1000.0f, 13750.0f, 90.0f, 0.32f, 270.0f, 13.0f, 17.0f, Kind::Superbike}, 0.0f, 1000.0f, assist, dt);
            CHECK(p.died);
            CHECK(p.hardest > 1.0f); // with a jolt
        }
    }
}

// Recorded: from 17 to 25 m/s in half a second, since the clutch went on with 2.5 times what the engine makes.
TEST(an_upshift_at_full_gas_catches_though_the_engine_is_as_strong_as_the_tyres) {
    // Recorded: a muscle car and a motorbike going into second. Both slipped for 1.4 s, until the car was as fast as the engine.
    struct Shift { Strip car; float speed, rpm; };
    const Shift shifts[]{{{800.0f, 5500.0f, 560.0f, 0.35f, 1700.0f, 7.5f, 4.7f}, 18.3f, 3800.0f},
        {{1000.0f, 13750.0f, 55.0f, 0.31f, 260.0f, 13.0f, 13.8f}, 8.1f, 8700.0f}};
    for (const float dt : kFrames) {
        for (const auto& shift : shifts) {
            Strip car = shift.car;
            car.car = car.wheel = shift.speed;
            car.rpm = shift.rpm;
            SlipClutch clutch;
            float apart = 0.0f; // the last time they turned differently
            for (float t = 0.0f; t < 2.0f; t += dt) {
                const float grip = clutch.update({std::min(1.0f, t / 0.1f), car.rpm, car.seen(), car.max, dt, false, true, car.revs(car.car)}, {0.15f, 0.1f});
                // What the engine did in the recordings: a clutch of 1.3 just held it.
                car.rpm = std::max(car.rpm + (1.12f - 0.85f * grip) * 8600.0f * dt, car.seen());
                car.step(grip * 0.85f * car.peak, dt);
                if (car.rpm - car.seen() > 0.04f * car.max) apart = t;
            }
            std::printf("    %.0f Nm: together after %.2f s\n", car.peak, apart);
            CHECK(apart < 0.7f);
        }
    }
}

TEST(an_upshift_is_no_free_boost) {
    for (const float dt : kFrames) {
        Strip car{850.0f, 8500.0f, 470.0f, 0.35f, 1500.0f, 19.5f, 10.0f};
        car.car = car.wheel = 17.0f;
        car.rpm = 6100.0f;
        SlipClutch clutch;
        float hardest = 0.0f, before = car.car;
        for (float t = 0.0f; t < 0.6f; t += dt) {
            const float grip = clutch.update({std::min(1.0f, t / 0.15f), car.rpm, car.seen(), car.max, dt, false, true, car.revs(car.car)}, {0.15f, 0.1f});
            car.rpm = std::max(car.rpm - 9000.0f * grip * dt, car.seen()); // the engine comes down to the wheels, and stays with them
            car.step(grip * 0.85f * car.peak, dt);
            if (t > 0.25f) hardest = std::max(hardest, (car.car - before) / dt);
            before = car.car;
        }
        const float own = car.peak * car.ratio / car.radius / car.mass;
        std::printf("    %.1f m/s2 after the shift, the engine alone %.1f\n", hardest, own);
        CHECK(hardest < 1.35f * own);
    }
}
