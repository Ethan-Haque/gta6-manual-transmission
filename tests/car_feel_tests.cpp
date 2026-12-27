#include "test.hpp"

#include "trans/car_feel.hpp"
#include "trans/free_rev.hpp"

#include <limits>

using namespace trans;

namespace {
// As recorded in the game.
CarFeel bike() { return car_feel(Kind::Superbike, 55.0f, 13750.0f); }
CarFeel tempesta() { return car_feel(Kind::Supercar, 475.0f, 8500.0f); }
CarFeel futo() { return car_feel(Kind::LightClassic, 147.0f, 7100.0f); }
CarFeel gauntlet() { return car_feel(Kind::OldMuscle, 457.0f, 5250.0f); }
CarFeel emperor() { return car_feel(Kind::OldSedan, 268.0f, 4800.0f); }
CarFeel hauler() { return car_feel(Kind::Truck, 1868.0f, 2200.0f); }
} // namespace

TEST(revs_climb_quickest_on_a_bike_and_slowest_in_a_truck) {
    CHECK(bike().rev_time < tempesta().rev_time);
    CHECK(tempesta().rev_time < futo().rev_time);
    CHECK(futo().rev_time < gauntlet().rev_time);
    CHECK(gauntlet().rev_time < emperor().rev_time);
    CHECK(emperor().rev_time < hauler().rev_time);
    CHECK_NEAR(0.5f * bike().rev_time, 0.23f, 0.03f); // seconds, with the default setting
    CHECK_NEAR(0.9f * hauler().fall_time, 1.9f, 0.1f);
}

TEST(a_tap_of_the_gas_does_not_throw_a_supercar_far_past_the_next_gear) {
    const auto feel = tempesta();
    FreeRev engine;
    float rpm = 4500.0f;
    for (int i = 0; i < 10; ++i) rpm = engine.update(rpm, 1.0f, 850.0f, 8500.0f, 0.01f, {0.5f * feel.rev_time, 0.9f * feel.fall_time});
    const float gained = (rpm - 4500.0f) / (8500.0f - 850.0f);
    CHECK(gained > 0.28f); // still enough for a wide gap between two gears
    CHECK(gained < 0.38f);
}

TEST(only_trucks_have_a_trucks_flywheel) {
    for (int i = 0; i < kKinds; ++i) {
        const auto kind = static_cast<Kind>(i);
        if (kind == Kind::Truck) continue;
        for (const float torque : {20.0f, 400.0f, 1200.0f})
            for (const float rpm : {4000.0f, 7000.0f, 14000.0f}) CHECK(0.3f * car_feel(kind, torque, rpm).inertia < 1.0f);
    }
    CHECK(hauler().inertia > 10.0f && hauler().inertia <= 15.0f);
}

TEST(a_bigger_engine_of_the_same_kind_is_a_little_lazier) {
    const auto small = car_feel(Kind::Sports, 250.0f, 7500.0f), big = car_feel(Kind::Sports, 700.0f, 6500.0f);
    CHECK(small.rev_time < big.rev_time);
    CHECK(small.inertia < big.inertia);
    CHECK(big.rev_time / small.rev_time < 1.4f);
}

TEST(car_feel_survives_bad_numbers) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (int i = 0; i < kKinds; ++i)
        for (const auto& f : {car_feel(static_cast<Kind>(i), nan, 7000.0f), car_feel(static_cast<Kind>(i), 400.0f, nan),
                 car_feel(static_cast<Kind>(i), 0.0f, 0.0f)})
            CHECK(f.inertia > 0.0f && f.inertia < 20.0f && f.rev_time > 0.0f && f.rev_time < 3.0f && f.fall_time > 0.0f && f.fall_time < 3.0f);
    const auto electric = car_feel(Kind::Electric, 500.0f, 6500.0f);
    CHECK_NEAR(electric.inertia, 1.0f, 1e-6f);
    CHECK_NEAR(electric.lever, 0.0f, 1e-6f);
}

TEST(peak_torque_keeps_the_highest_until_the_next_car) {
    PeakTorque peak;
    peak.update(362.0f);
    peak.update(507.0f);
    peak.update(std::numeric_limits<float>::quiet_NaN());
    CHECK_NEAR(peak.update(364.0f), 507.0f, 1e-3f);
    peak.reset();
    CHECK_NEAR(peak.update(230.0f), 230.0f, 1e-3f);
}
