#include "test.hpp"

#include "trans/parking.hpp"

#include <limits>

using namespace trans;

TEST(a_car_left_in_gear_stalls) {
    CHECK(stalls_when_left(1, true, false));
    CHECK(stalls_when_left(-1, true, false));
    CHECK(!stalls_when_left(0, true, false));  // neutral
    CHECK(!stalls_when_left(1, false, false)); // stalling is off
    CHECK(!stalls_when_left(1, true, true));   // no clutch pedal
}

TEST(a_left_car_rolls_out_and_is_held_until_someone_gets_in) {
    ParkingBrake brake;
    CHECK(!brake.update(0.0f, false)); // nothing was left
    brake.leave(false);
    CHECK(!brake.update(9.0f, false));
    CHECK(!brake.update(std::numeric_limits<float>::quiet_NaN(), false));
    CHECK(!brake.update(2.5f, false));
    CHECK(brake.update(0.8f, false));
    CHECK(brake.update(1.5f, false)); // and stays held
    CHECK(!brake.update(0.0f, true));
    CHECK(!brake.watching());
    CHECK(!brake.update(0.0f, false));
    brake.leave(true); // in gear, as recorded
    CHECK(brake.update(2.5f, false));
}
