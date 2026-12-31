#include "test.hpp"

#include "game/hooked_entry.hpp"
#include "input/key_route.hpp"

#include <array>

using input::KeyFilter;
using input::KeyRoute;
using input::KeySet;

namespace {
KeySet keys(std::initializer_list<int> codes) {
    KeySet set;
    for (const int code : codes) set.set(static_cast<std::size_t>(code));
    return set;
}

using Code = std::array<std::uint8_t, 19>;
constexpr Code kFunction{0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8D, 0xB1, 0x10, 0x07, 0, 0};
} // namespace

TEST(keys_that_never_reach_the_pad_are_the_games) {
    KeyRoute route;
    CHECK(!route.update({true, 0.0f, true}, 1000));
    CHECK(!route.update({true, 0.0f, true}, 1200)); // a slow trigger
    CHECK(route.update({true, 0.0f, true}, 1300));
    CHECK(route.update({false, 0.0f, true}, 1400)); // still known after W is let go
}

TEST(keys_that_become_a_trigger_are_the_pads) {
    KeyRoute route;
    CHECK(!route.update({true, 0.0f, true}, 1000));
    for (std::uint64_t t = 1100; t < 3000; t += 100) CHECK(!route.update({true, 1.0f, false}, t));
}

TEST(w_on_the_stick_is_not_taken_for_the_games_key) {
    KeyRoute route;
    for (std::uint64_t t = 1000; t < 3000; t += 100) CHECK(!route.update({true, 0.0f, false}, t));
}

TEST(a_resting_pad_says_nothing_without_w) {
    KeyRoute route;
    for (std::uint64_t t = 1000; t < 3000; t += 100) CHECK(!route.update({false, 0.0f, true}, t));
    CHECK(!route.update({true, 0.0f, true}, 3000)); // the time before does not count
}

TEST(short_taps_of_w_do_not_add_up) {
    KeyRoute route;
    for (std::uint64_t t = 1000; t < 3000; t += 200) {
        CHECK(!route.update({true, 0.0f, true}, t));
        CHECK(!route.update({false, 0.0f, true}, t + 100));
    }
}

TEST(the_route_changes_back_when_w_presses_the_trigger) {
    KeyRoute route;
    route.update({true, 0.0f, true}, 1000);
    CHECK(route.update({true, 0.0f, true}, 1300));
    CHECK(!route.update({true, 1.0f, false}, 1400));
}

TEST(only_the_mods_keys_are_kept_from_the_game) {
    KeyFilter filter;
    CHECK(filter.update(keys({'W', 'E'}), keys({'E', 'Q'})) == keys({'E'}));
}

TEST(a_key_stays_whose_it_was_until_it_is_let_go) {
    KeyFilter filter;
    filter.update(keys({'E'}), keys({'E'}));
    CHECK(filter.update(keys({'E'}), {}) == keys({'E'})); // the claim ended: no late press for the game
    CHECK(filter.update({}, {}).none());
    CHECK(filter.update(keys({'E'}), {}).none());
    CHECK(filter.update(keys({'E'}), keys({'E'})).none()); // the game's already
}

TEST(a_key_for_walking_goes_back_when_the_claim_ends) {
    KeyFilter filter;
    CHECK(filter.update(keys({'W', 'E'}), keys({'W', 'E'})) == keys({'W', 'E'}));
    CHECK(filter.update(keys({'W', 'E'}), {}) == keys({'E'}));
    CHECK(filter.update(keys({'W', 'E'}), keys({'W', 'E'})) == keys({'E'})); // the game's until it is let go
    CHECK(filter.update(keys({'E'}), keys({'W', 'E'})) == keys({'E'}));
    CHECK(filter.update(keys({'W', 'E'}), keys({'W', 'E'})) == keys({'W', 'E'}));
}

TEST(a_function_is_known_behind_somebodys_jump) {
    Code near_jump = kFunction, far_jump = kFunction;
    near_jump[0] = 0xE9;
    for (std::size_t i = 1; i < 12; ++i) near_jump[i] = 0x90;
    far_jump[0] = 0xFF; far_jump[1] = 0x25;
    for (std::size_t i = 2; i < 14; ++i) far_jump[i] = 0xAA;
    CHECK(hooks::is_hooked_entry(near_jump, kFunction));
    CHECK(hooks::is_hooked_entry(far_jump, kFunction));
    CHECK(!hooks::is_hooked_entry(kFunction, kFunction)); // the pattern finds that one
    near_jump[15] = 0;
    far_jump[18] = 1;
    CHECK(!hooks::is_hooked_entry(near_jump, kFunction));
    CHECK(!hooks::is_hooked_entry(far_jump, kFunction));
    CHECK(!hooks::is_hooked_entry(std::span(near_jump).first(10), kFunction));
}
