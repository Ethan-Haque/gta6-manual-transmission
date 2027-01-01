#include "test.hpp"

#include "trans/getting_out.hpp"

using trans::GettingOut;
using Told = GettingOut::Told;

namespace { constexpr float kDt = 1.0f / 60.0f; }

TEST(getting_out_is_told_by_the_game) {
    GettingOut out;
    CHECK(!out.update(Told::No, true, false, kDt));
    CHECK(out.update(Told::Yes, true, false, kDt));
    CHECK(out.on());
    CHECK(!out.update(Told::No, true, false, kDt)); // broken off
    CHECK(out.update(Told::Yes, true, false, kDt));
    CHECK(!out.update(Told::Yes, false, false, kDt)); // somebody else's car
}

TEST(a_native_that_never_says_no_does_not_count) {
    GettingOut out;
    for (int i = 0; i < 100; ++i) CHECK(!out.update(Told::Yes, true, false, kDt));
    CHECK(!out.update(Told::No, true, false, kDt));
    CHECK(out.update(Told::Yes, true, false, kDt));
    out.reset(); // the next car
    CHECK(!out.on());
    CHECK(!out.update(Told::Yes, true, false, kDt));
}

TEST(climbing_out_of_a_rolling_car_counts_after_a_moment) {
    for (const auto told : {Told::Unknown, Told::Yes}) {
        GettingOut out;
        CHECK(!out.update(told, true, true, kDt));
        CHECK(!out.update(told, true, false, kDt));
        for (int i = 0; i < 3; ++i) CHECK(!out.update(told, true, true, kDt));
        for (int i = 0; i < 10; ++i) (void)out.update(told, true, true, kDt);
        CHECK(out.on());
        CHECK(!out.update(told, true, false, kDt));
    }
}

// Recorded: clutch in, rolling to a stop at 0.7 m/s, the game gave the car what it gives one whose driver climbs out.
TEST(a_driver_who_stays_by_the_games_word_is_not_getting_out) {
    GettingOut out;
    for (int i = 0; i < 100; ++i) CHECK(!out.update(Told::No, true, true, kDt));
    CHECK(out.denied());
    CHECK(out.update(Told::Yes, true, true, kDt)); // now they do
    CHECK(!out.denied());
    for (int i = 0; i < 10; ++i) (void)out.update(Told::Yes, true, true, kDt);
    CHECK(out.update(Told::No, true, true, kDt)); // the car still shows it
    CHECK(!out.update(Told::No, true, false, kDt));
}
