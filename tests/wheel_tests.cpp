#include "test.hpp"

#include "input/wheel.hpp"

TEST(one_flick_of_the_wheel_is_one_gear) {
    wheel::Flicks f;
    CHECK_EQ(f.add(120, 1000), 1);
    CHECK_EQ(f.add(120, 1030), 0);
    CHECK_EQ(f.add(240, 1060), 0);
    CHECK_EQ(f.add(120, 1300), 1);
}

TEST(turning_the_wheel_back_counts_at_once) {
    wheel::Flicks f;
    CHECK_EQ(f.add(-120, 1000), -1);
    CHECK_EQ(f.add(120, 1040), 1);
    CHECK_EQ(f.add(-120, 1080), -1);
}

TEST(a_fine_wheel_needs_a_whole_notch) {
    wheel::Flicks f;
    CHECK_EQ(f.add(30, 1000), 0);
    CHECK_EQ(f.add(30, 1010), 0);
    CHECK_EQ(f.add(60, 1020), 1);
    CHECK_EQ(f.add(60, 2000), 0);
}

TEST(wheel_echo_ends) {
    CHECK_EQ(wheel::echo(0, 100), 0); // never moved
    CHECK_EQ(wheel::echo(1000, 1000), wheel::kEchoButtons);
    CHECK_EQ(wheel::echo(1000, 1090), wheel::kEchoButtons); // 40 ms late, held for 50
    CHECK_EQ(wheel::echo(1000, 1000 + wheel::kEchoMs), 0);  // the controller's own D-pad works again
}
