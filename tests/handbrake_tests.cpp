#include "test.hpp"

#include "trans/handbrake.hpp"

#include <limits>

using namespace trans;
using State = Handbrake::State;
using Change = Handbrake::Change;

namespace {

constexpr float kStep = 0.02f;

Handbrake car(std::optional<bool> on) {
    Handbrake brake;
    brake.enter(on);
    brake.update({}, kStep);
    return brake;
}

// Holds the button for a time and lets go of it.
Change press(Handbrake& brake, HandbrakeInput in, float seconds) {
    in.button = true;
    for (float t = 0.0f; t < seconds; t += kStep)
        if (const auto change = brake.update(in, kStep); change != Change::None) return change;
    in.button = false;
    return brake.update(in, kStep);
}

HandbrakeInput pulling_away() {
    HandbrakeInput in;
    in.gear = in.engine_on = true;
    in.engagement = 0.3f;
    in.bite = 0.15f;
    in.throttle = 0.4f;
    return in;
}

} // namespace

TEST(getting_out_of_a_standing_car_sets_the_handbrake) {
    auto brake = car(false);
    CHECK(brake.leave(0.3f));
    CHECK(brake.on());
}

TEST(nobody_sets_it_in_a_car_the_player_jumps_out_of) {
    auto brake = car(false);
    CHECK(!brake.leave(5.0f));
    CHECK(!brake.leave(-5.0f));
    CHECK(!brake.leave(std::numeric_limits<float>::quiet_NaN()));
    auto locked = car(true);
    CHECK(locked.leave(5.0f)); // it was on
}

TEST(a_car_is_found_as_it_was_left) {
    CHECK(car(true).state() == State::On);
    CHECK(car(false).state() == State::Off);
    CHECK(car(true).find(0.0f, 900.0f, false) == Change::None);
    CHECK(car(false).find(0.0f, 900.0f, false) == Change::None);
}

TEST(another_car_was_parked_if_its_engine_is_off) {
    auto parked = car(std::nullopt);
    CHECK(parked.state() == State::Unknown);
    CHECK(parked.holds());
    CHECK(!parked.on());
    CHECK(parked.find(0.0f, 0.0f, false) == Change::None); // the engine is not known yet
    CHECK(parked.find(0.0f, 900.0f, false) == Change::FoundOn);
    CHECK(parked.on());
    auto taken = car(std::nullopt);
    CHECK(taken.find(880.0f, 900.0f, false) == Change::FoundOff);
    CHECK(!taken.holds());
    auto rolling = car(std::nullopt);
    HandbrakeInput in;
    in.speed = 4.0f;
    CHECK(rolling.update(in, kStep) == Change::FoundOff);
}

TEST(a_tap_at_a_standstill_switches_it) {
    auto brake = car(false);
    CHECK(press(brake, {}, 0.1f) == Change::Set);
    CHECK(brake.on());
    CHECK(press(brake, {}, 0.1f) == Change::Released);
    CHECK(!brake.on());
}

TEST(holding_the_button_is_the_games_own_handbrake) {
    auto brake = car(false);
    CHECK(press(brake, {}, 1.0f) == Change::None);
    CHECK(!brake.on());
    auto set = car(true);
    CHECK(press(set, {}, 1.0f) == Change::None);
    CHECK(set.on());
}

TEST(a_tap_while_driving_only_releases) {
    HandbrakeInput fast;
    fast.speed = 12.0f;
    auto brake = car(false);
    CHECK(press(brake, fast, 0.1f) == Change::None);
    CHECK(!brake.on());
    auto locked = car(true);
    CHECK(press(locked, fast, 0.1f) == Change::Released);
    // Pressed in a slide that ends in a standstill.
    auto slide = car(false);
    fast.button = true;
    slide.update(fast, kStep);
    CHECK(slide.update({}, kStep) == Change::None);
    HandbrakeInput gas;
    gas.throttle = 0.5f;
    CHECK(press(slide, gas, 0.1f) == Change::None);
}

TEST(a_button_held_while_getting_in_is_not_a_tap) {
    Handbrake brake;
    brake.enter(true);
    CHECK(press(brake, {}, 0.1f) == Change::None);
    CHECK(brake.on());
}

TEST(pulling_away_releases_it) {
    auto brake = car(true);
    CHECK(brake.update(pulling_away(), kStep) == Change::PulledAway);
    CHECK(!brake.on());
}

TEST(it_stays_on_until_the_car_really_pulls_away) {
    const auto stays = [](auto change) {
        auto brake = car(true);
        auto in = pulling_away();
        change(in);
        return brake.update(in, kStep) == Change::None && brake.on();
    };
    CHECK(stays([](HandbrakeInput& in) { in.throttle = 0.0f; })); // the engine stalls against it
    CHECK(stays([](HandbrakeInput& in) { in.engagement = 0.1f; }));
    CHECK(stays([](HandbrakeInput& in) { in.gear = false; }));
    CHECK(stays([](HandbrakeInput& in) { in.engine_on = false; }));
    CHECK(stays([](HandbrakeInput& in) { in.brake = 1.0f; }));
}

TEST(the_button_does_not_set_it_again_after_pulling_away) {
    auto brake = car(true);
    auto in = pulling_away();
    in.button = true;
    CHECK(brake.update(in, kStep) == Change::PulledAway);
    in.button = false;
    CHECK(brake.update(in, kStep) == Change::None);
    CHECK(!brake.on());
}

TEST(the_last_cars_are_remembered) {
    HandbrakeMemory<int> memory;
    CHECK(!memory.find(1));
    memory.remember(1, true);
    memory.remember(2, false);
    memory.remember(1, false);
    CHECK_EQ(memory.cars().size(), std::size_t{2});
    CHECK(memory.find(1) == std::optional<bool>(false));
    for (int i = 10; i < 18; ++i) memory.remember(i, true);
    CHECK_EQ(memory.cars().size(), HandbrakeMemory<int>::kCars);
    CHECK(!memory.find(1));
    memory.remember(20, true, false); // limited: the game's handbrake must not stay on
    CHECK(memory.find(20) == std::optional<bool>(true));
    CHECK(!memory.take(20));
    CHECK(!memory.find(20));
    CHECK(memory.take(16) == std::optional<bool>(true));
    CHECK(!memory.find(16));
    memory.forget(17);
    CHECK(!memory.find(17));
}

TEST(a_car_taken_from_someone_has_no_handbrake_on) {
    trans::Handbrake brake;
    brake.enter(std::nullopt);
    CHECK(brake.find(0.0f, 800.0f, true) == trans::Handbrake::Change::FoundOff); // its engine may stand during the theft
    CHECK(!brake.holds());

    brake.enter(std::nullopt);
    brake.find(0.0f, 800.0f, false);
    CHECK(brake.on());
    CHECK(brake.find(0.0f, 800.0f, true) == trans::Handbrake::Change::FoundOff); // it only shows a moment later
    CHECK(!brake.on());
    CHECK(brake.find(0.0f, 800.0f, true) == trans::Handbrake::Change::None);

    brake.leave(0.0f); // set by the player it stays
    CHECK(brake.find(0.0f, 800.0f, true) == trans::Handbrake::Change::None && brake.on());
    brake.enter(true);
    CHECK(brake.find(0.0f, 800.0f, true) == trans::Handbrake::Change::None && brake.on());
}

TEST(a_car_left_stalled_is_remembered) {
    trans::HandbrakeMemory<int> memory;
    memory.remember(1, true, true, true);
    memory.remember(2, true);
    memory.remember(3, true, false, true); // also one the mod does not work
    CHECK(memory.left_stalled(1) && !memory.left_stalled(2) && memory.left_stalled(3) && !memory.left_stalled(4));
    memory.take(1);
    CHECK(!memory.left_stalled(1));
}

TEST(a_car_whose_engine_ran_is_remembered) {
    trans::HandbrakeMemory<int> memory;
    memory.remember(1, true, true, false, true);
    memory.remember(2, true, true, true);
    CHECK(memory.has_run(1) && !memory.has_run(2) && !memory.has_run(3));
    memory.take(1);
    CHECK(!memory.has_run(1));
}
