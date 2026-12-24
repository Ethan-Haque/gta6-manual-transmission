#include "test.hpp"

#include "trans/car_feel.hpp"

#include <limits>

using namespace trans;

TEST(reference_car_keeps_the_settings) {
    const auto f = car_feel(kReferenceTorque, kReferenceRpm);
    CHECK_NEAR(f.inertia, 1.0f, 1e-5f);
    CHECK_NEAR(f.rev_time, 1.0f, 1e-5f);
}

TEST(bigger_engines_are_heavier_and_lazier_but_only_a_little) {
    const auto small = car_feel(230.0f, 6500.0f), big = car_feel(507.0f, 7100.0f), truck = car_feel(1850.0f, 2200.0f);
    CHECK(small.inertia > 0.75f && small.inertia < 1.0f);
    CHECK(big.inertia > 1.0f && big.inertia < 1.25f);
    CHECK(small.rev_time < big.rev_time);
    CHECK(truck.inertia > 10.0f && truck.inertia <= 15.0f && truck.rev_time <= 1.5f);
    CHECK(truck.inertia > big.inertia && truck.rev_time > big.rev_time);
}

TEST(car_feel_survives_bad_numbers) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (const auto& f : {car_feel(nan, 7000.0f), car_feel(400.0f, nan), car_feel(0.0f, 7000.0f), car_feel(400.0f, 0.0f)}) {
        CHECK_NEAR(f.inertia, 1.0f, 1e-6f);
        CHECK_NEAR(f.rev_time, 1.0f, 1e-6f);
    }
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

TEST(only_a_trucks_revs_fall_slowly) {
    CHECK_NEAR(0.9f * car_feel(1850.0f, 2200.0f).fall_time, 1.9f, 0.1f); // seconds, with the default setting
    for (const float max : {5800.0f, 6500.0f, 7100.0f}) {
        const auto car = car_feel(400.0f, max);
        CHECK_NEAR(car.fall_time, car.rev_time, 1e-6f);
    }
    CHECK_NEAR(CarFeel{}.fall_time, 1.0f, 1e-6f);
}
