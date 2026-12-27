#include "test.hpp"

#include "trans/theft.hpp"

using trans::TheftWatch;

TEST(a_car_that_needs_keys_is_locked_until_the_game_starts_it) {
    TheftWatch theft;
    theft.enter(false);
    for (int i = 0; i < 100; ++i) {
        theft.update(true, false);
        CHECK(theft.locked() && !theft.released());
    }
    theft.update(true, true);
    CHECK(!theft.locked() && theft.released() && theft.ran());
    theft.update(true, true);
    CHECK(!theft.locked() && !theft.released()); // told once
}

TEST(a_car_is_free_when_it_needs_no_keys_any_more) {
    TheftWatch theft;
    theft.enter(false);
    theft.update(true, false);
    theft.update(false, false);
    CHECK(!theft.locked() && theft.released() && !theft.ran());
}

TEST(a_car_without_need_for_keys_or_with_a_running_engine_is_never_locked) {
    TheftWatch parked, running;
    parked.enter(false);
    running.enter(false);
    for (int i = 0; i < 10; ++i) {
        parked.update(false, false);
        running.update(true, true);
        CHECK(!parked.locked() && !parked.released() && !running.locked() && !running.released());
    }
}

TEST(a_stolen_car_that_stalls_can_be_started_again) {
    TheftWatch theft;
    theft.enter(false);
    theft.update(true, false);
    theft.update(true, true);
    theft.update(true, false);
    CHECK(!theft.locked());
    theft.enter(theft.ran()); // out and in again
    theft.update(true, false);
    CHECK(!theft.locked() && !theft.released());
    theft.enter(false); // another car
    theft.update(true, false);
    CHECK(theft.locked());
}
