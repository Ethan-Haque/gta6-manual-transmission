#include "test.hpp"

#include "config.hpp"
#include "input/runner_keys.hpp"

namespace {
constexpr std::uint16_t kA = 0x1000, kB = 0x2000, kX = 0x4000, kLb = 0x0100, kRb = 0x0200;

std::uint32_t keys_of(const char* names) { return runner_keys::bound_keys(keys::parse_list(names)); }
} // namespace

TEST(keys_do_not_press_the_mods_pad_buttons) {
    CHECK_EQ(runner_keys::buttons(keys_of("X")), kX); // start engine, not shift down
    CHECK_EQ(runner_keys::buttons(keys_of("R, TAB")), kB | kLb);
    CHECK_EQ(runner_keys::buttons(keys_of("Z, W, PAD_B")), 0);
}

TEST(the_mods_keys_are_hidden_from_the_game) {
    const auto own = keys_of("LSHIFT, E, Q, X");
    CHECK_EQ(runner_keys::hidden(0, own, keys_of("LSHIFT")), kA);
    CHECK_EQ(runner_keys::hidden(0, own, keys_of("Q")), kRb);
    CHECK_EQ(runner_keys::hidden(kLb | kB, own, 0), kLb | kB); // a real controller
}

TEST(e_is_another_button_in_larp) {
    constexpr std::uint16_t kRight = 0x0008;
    CHECK_EQ(runner_keys::hidden(0, keys_of("E"), keys_of("E")), kRight | kRb);
    CHECK_EQ(runner_keys::hidden(kRight, keys_of("Q"), keys_of("E")), 0); // the game's own E
}

TEST(the_games_own_keys_still_reach_it) {
    const auto own = keys_of("LSHIFT, E, Q, X");
    CHECK_EQ(runner_keys::hidden(0, own, keys_of("LSHIFT, SPACE")) & kA, 0); // handbrake with the clutch in
    CHECK_EQ(runner_keys::hidden(kLb, own, keys_of("TAB")), 0);              // the weapon wheel
    CHECK_EQ(runner_keys::hidden(kLb, own, keys_of("LSHIFT")), kLb | kA);
}

TEST(a_button_that_outlasts_its_key_still_belongs_to_it) {
    runner_keys::Linger linger;
    const auto x = keys_of("X");
    CHECK_EQ(linger.update(0, 1000), 0u);
    CHECK_EQ(linger.update(x, 1010), x);
    CHECK_EQ(linger.update(0, 1060), x);
    CHECK_EQ(linger.update(0, 1200), 0u);
}

TEST(default_keys_do_not_clash) {
    const auto b = default_config().bindings;
    std::vector<keys::Binding> seen;
    for (const auto* list : {&b.shift_up, &b.shift_down, &b.neutral, &b.clutch, &b.engine_start, &b.throttle, &b.open_menu})
        for (const auto& k : *list) {
            for (const auto& other : seen) CHECK(!(other == k));
            seen.push_back(k);
        }
}
