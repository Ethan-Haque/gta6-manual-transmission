#include "test.hpp"

#include "trans/at_wheel.hpp"

using trans::at_wheel;

namespace {
constexpr int kNobody = 0, kPlayer = 1, kOther = 2;
}

TEST(at_wheel_in_the_drivers_seat) {
    CHECK(at_wheel(kPlayer, kPlayer, kNobody, -1));
    CHECK(at_wheel(kPlayer, kPlayer, kNobody, -3)); // whatever the other native says
}

TEST(at_wheel_not_while_somebody_else_drives) {
    CHECK(!at_wheel(kOther, kPlayer, kNobody, 0));
    CHECK(!at_wheel(kOther, kPlayer, kNobody, 2));
    CHECK(!at_wheel(kOther, kPlayer, kNobody, -1)); // pulling them out
    CHECK(!at_wheel(kOther, kPlayer, kNobody, -3));
}

TEST(at_wheel_not_from_another_seat_of_an_empty_car) {
    CHECK(!at_wheel(kNobody, kPlayer, kNobody, 0));
    CHECK(!at_wheel(kNobody, kPlayer, kNobody, 2));
}

TEST(at_wheel_while_climbing_in_or_out) {
    CHECK(at_wheel(kNobody, kPlayer, kNobody, -1));
    CHECK(at_wheel(kNobody, kPlayer, kNobody, -3)); // no seat known
}
