#include "trans/gearbox.hpp"
#include "test.hpp"

#include "trans/starter.hpp"

using trans::Starter;

TEST(starter_cranks_until_the_engine_idles) {
    Starter s;
    CHECK(s.update(0.0f, 650.0f, 0.1f) == Starter::Result::None);
    s.begin();
    for (int i = 0; i < 8; ++i) CHECK(s.update(0.0f, 650.0f, 0.1f) == Starter::Result::None);
    CHECK(s.cranking());
    CHECK(s.update(650.0f, 650.0f, 0.1f) == Starter::Result::Running);
    CHECK(!s.cranking());
}

TEST(starter_asks_again_and_gives_up_in_the_end) {
    Starter s;
    s.begin();
    int again = 0, instantly = 0, gave_up = 0;
    for (int i = 0; i < 100; ++i) {
        const auto result = s.update(0.0f, 650.0f, 0.1f);
        again += result == Starter::Result::Again;
        instantly += result == Starter::Result::Instantly;
        CHECK(gave_up == 0 || result == Starter::Result::None);
        gave_up += result == Starter::Result::GaveUp;
    }
    CHECK_EQ(again, 3);
    CHECK_EQ(instantly, 1);
    CHECK_EQ(gave_up, 1);
    CHECK(!s.cranking());
    s.begin(); // and starts afresh
    CHECK(s.cranking() && s.time() < 0.01f);
}

TEST(an_engine_found_off_can_be_started) {
    trans::EngineWatch watch;
    trans::Gearbox box;
    box.reset(true);
    for (int i = 0; i < 50; ++i) watch.update(0.0f, 1000.0f, true, false, 0.016f);
    CHECK(watch.stopped() && !watch.off()); // the game may still start it
    for (int i = 0; i < 20; ++i) watch.update(0.0f, 1000.0f, true, false, 0.016f);
    CHECK(watch.off());
    trans::DriverInput start;
    start.engine_start = true;
    CHECK(box.update(0.016f, start, {}).event != trans::Event::Started); // it believed the engine ran
    box.set_running(false);
    CHECK(!box.update(0.016f, {}, {}).engine_on);
    CHECK(box.update(0.016f, start, {}).event == trans::Event::Started);
}

TEST(a_running_starting_or_unknown_engine_is_not_off) {
    trans::EngineWatch watch;
    for (int i = 0; i < 100; ++i) {
        watch.update(300.0f, 1000.0f, true, false, 0.1f); // struggling
        CHECK(!watch.off());
        watch.update(0.0f, 1000.0f, true, true, 0.1f);    // the starter turns
        CHECK(!watch.off());
        watch.update(0.0f, 0.0f, true, false, 0.1f);
        CHECK(!watch.off());
    }
    watch.update(1000.0f, 1000.0f, false, false, 0.1f);
    CHECK(watch.running());
    watch.give_up();
    for (int i = 0; i < 100; ++i) watch.update(0.0f, 1000.0f, true, false, 0.1f);
    CHECK(watch.stopped() && !watch.off() && !watch.waiting()); // only the player tries again
}

TEST(without_stalling_an_engine_that_is_off_starts_by_itself) {
    trans::GearboxConfig config;
    config.stalling = false;
    trans::Gearbox box(config);
    box.set_running(false);
    CHECK(box.update(0.016f, {}, {}).event == trans::Event::Started);
}

TEST(the_game_has_time_to_start_the_engine_while_the_player_gets_in) {
    trans::EngineWatch watch;
    watch.enter(true);
    for (int i = 0; i < 31; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(!watch.off() && watch.waiting() && watch.starting());
    watch.update(400.0f, 800.0f, true, false, 0.1f); // it turns: nothing to stall yet
    CHECK(watch.starting());
    watch.update(800.0f, 800.0f, true, false, 0.1f);
    CHECK(watch.running() && !watch.starting());
    watch.update(400.0f, 800.0f, true, false, 0.1f); // from now on it can stall
    CHECK(!watch.starting());
    for (int i = 0; i < 12; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(watch.off()); // and is soon known to be off
}

TEST(an_engine_the_game_leaves_off_is_off_in_the_end) {
    trans::EngineWatch watch;
    watch.enter(true);
    for (int i = 0; i < 37; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(watch.off() && !watch.starting());
    watch.update(300.0f, 800.0f, false, false, 0.1f); // started late after all: the car must stay awake for it
    CHECK(watch.turning() && !watch.starting());
    watch.enter(false); // left by the player: the game does not start it
    for (int i = 0; i < 12; ++i) watch.update(0.0f, 800.0f, true, false, 0.1f);
    CHECK(watch.off());
}
