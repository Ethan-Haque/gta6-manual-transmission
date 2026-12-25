#include "test.hpp"

#include "config.hpp"
#include "input/pad_router.hpp"
#include "trans/drive_input.hpp"
#include "trans/gearbox.hpp"

using input::Hidden;
using input::Pad;
using input::PadRouter;
using Result = PadRouter::Result;

namespace {
constexpr std::uint32_t kB = 0x0008, kX = 0x0010, kRB = 0x0800, kRight = 0x0200, kUp = 0x0040; // GameInput
constexpr std::uint16_t kXiB = 0x2000, kXiX = 0x4000, kXiRB = 0x0200;

trans::PedalContext in_gear(int gear, float speed = 10.0f) {
    trans::PedalContext c;
    c.gear = gear;
    c.engagement = 1.0f;
    c.speed = speed;
    c.forward = gear < 0 ? -speed : speed;
    return c;
}

Hidden hide(std::uint16_t buttons) { Hidden h; h.buttons = buttons; return h; }
PadRouter::Moment at(std::uint64_t now) { return {now, false, nullptr, nullptr}; }
std::uint32_t none() { return 0; }
std::uint32_t f_key() { return runner_keys::held_keys([](std::uint16_t code) { return code == 'F'; }); }
std::uint16_t dpad_right() { return 0x0008; }
}

TEST(pad_buttons_translate_both_ways) {
    for (std::uint32_t bit = 1; bit <= 0x2000; bit <<= 1) CHECK_EQ(input::to_gameinput(input::to_xinput(bit)), bit);
    CHECK_EQ(input::to_xinput(kB | kX | kRB), kXiB | kXiX | kXiRB);
    CHECK_EQ(input::to_xinput(0x4000), 0);
}

TEST(a_pad_is_unchanged_until_routing_starts) {
    PadRouter r;
    Pad pad{kB | kX, 0.4f, 0.8f};
    CHECK(r.apply(pad, at(1000)) == Result::Unrouted);
    CHECK_EQ(pad.buttons, kB | kX);
    CHECK_NEAR(pad.left, 0.4f, 1e-6f);
    CHECK_NEAR(pad.right, 0.8f, 1e-6f);
}

TEST(routing_hides_the_mods_buttons_and_keeps_the_others) {
    PadRouter r;
    auto hidden = hide(kXiB);
    hidden.blocked = kXiRB;
    r.set_routing(true, in_gear(2), hidden);
    Pad pad{kB | kX | kRB, 0.0f, 0.5f};
    CHECK(r.apply(pad, at(1000)) == Result::Routed);
    CHECK_EQ(pad.buttons, kX);
    CHECK_NEAR(pad.right, 0.5f, 1e-6f);
    CHECK_NEAR(r.player_throttle(), 0.5f, 1e-6f);
}

TEST(in_the_pause_menu_the_pad_is_the_games) {
    PadRouter r;
    r.set_routing(true, in_gear(-1), hide(kXiB));
    r.set_captured(0xFFFF);
    r.set_override(true, 1.0f);
    Pad pad{kB, 0.3f, 0.6f};
    CHECK(r.apply(pad, {1000, true, &none, nullptr}) == Result::Paused);
    CHECK_EQ(pad.buttons, kB);
    CHECK_NEAR(pad.left, 0.3f, 1e-6f);
    CHECK_NEAR(pad.right, 0.6f, 1e-6f);
}

TEST(reverse_swaps_the_pedals_and_standing_on_the_brake_holds_the_car) {
    PadRouter r;
    r.set_routing(true, in_gear(-1, 3.0f), {});
    Pad pad{0, 0.0f, 0.7f};
    r.apply(pad, at(1000));
    CHECK_NEAR(pad.left, 0.7f, 1e-6f);
    CHECK_NEAR(pad.right, 0.0f, 1e-6f);
    r.set_routing(true, in_gear(1, 0.0f), {});
    pad = {0, 0.9f, 0.0f};
    r.apply(pad, at(1010));
    CHECK_NEAR(pad.left, 0.0f, 1e-6f); // or the game would reverse
    CHECK(r.wants_handbrake());
    CHECK_NEAR(r.held_brake(), 0.9f, 1e-6f);
    r.set_routing(false, {}, {});
    CHECK(!r.wants_handbrake());
    CHECK_NEAR(r.held_brake(), 0.0f, 1e-6f);
}

TEST(a_trigger_used_as_the_clutch_does_not_brake) {
    PadRouter r;
    Hidden hidden;
    hidden.left_trigger = true;
    r.set_routing(true, in_gear(3), hidden);
    Pad pad{0, 1.0f, 0.5f};
    r.apply(pad, at(1000));
    CHECK_NEAR(pad.left, 0.0f, 1e-6f);
    CHECK_NEAR(r.player_brake(), 0.0f, 1e-6f);
}

TEST(a_key_throttle_is_eased_and_a_trigger_is_not) {
    PadRouter r;
    r.set_routing(true, in_gear(2), {});
    r.route({}, 1000);
    CHECK_NEAR(r.route({1.0f, 0.0f}, 1010).throttle, 1.0f, 1e-6f);
    r.set_key_throttle(true);
    r.route({}, 1020);
    const float soon = r.route({1.0f, 0.0f}, 1055).throttle;
    CHECK(soon > 0.05f && soon < 0.2f);
    for (std::uint64_t t = 1060; t < 1500; t += 10) r.route({1.0f, 0.0f}, t);
    CHECK_NEAR(r.player_throttle(), 1.0f, 1e-6f);
    r.set_key_throttle(false);
    const float later = r.route({0.0f, 0.0f}, 1540).throttle;
    CHECK(later > 0.5f && later < 1.0f);
}

TEST(override_replaces_the_pedals_and_the_menu_takes_its_buttons) {
    PadRouter r;
    r.set_captured(0x0001 | kXiB); // D-pad up, B
    r.set_override(true, 0.25f);
    Pad pad{kUp | kB | kX, 1.0f, 1.0f};
    CHECK(r.apply(pad, at(1000)) == Result::Unrouted);
    CHECK_EQ(pad.buttons, kX);
    CHECK_NEAR(pad.right, 0.25f, 1e-6f);
    CHECK_NEAR(pad.left, 0.0f, 1e-6f);
}

TEST(under_view_the_hidden_buttons_are_the_games) {
    constexpr std::uint32_t kView = 0x0002, kMenu = 0x0001;
    PadRouter r;
    r.set_layer({true, 0x0020, 0x0010});
    auto hidden = hide(kXiB);
    hidden.blocked = kXiRB;
    r.set_routing(true, in_gear(2), hidden);
    const auto game = [&r](std::uint32_t buttons, std::uint64_t now) {
        Pad pad{buttons, 0.0f, 0.0f};
        r.apply(pad, at(now));
        return pad.buttons;
    };
    CHECK_EQ(game(kView, 1000), 0u);
    CHECK_EQ(game(kView | kB | kRB, 1010), kB | kRB);
    CHECK_EQ(r.layered(), kXiB | kXiRB);
    r.set_captured(kXiB); // the menu comes first
    CHECK_EQ(game(kView | kB | kRB, 1020), kRB);
    r.set_captured(0);
    game(0, 1030);
    CHECK_EQ(game(kB, 1040), 0u); // the mod's again
    r.set_routing(false, {}, {}); // manual mode off: the menu still has to open
    game(0, 2000);
    CHECK_EQ(game(kView, 2010), 0u);
    CHECK_EQ(game(kView | kMenu, 2020), 0u);
}

TEST(the_router_tells_what_the_game_got) {
    PadRouter r;
    r.set_routing(true, in_gear(2), hide(0x0008)); // D-pad right starts a dead engine
    Pad pad{kRight | kUp, 0.0f, 0.0f};
    r.apply(pad, at(1000));
    CHECK_EQ(r.passed(), 0x0001);
    r.set_routing(true, in_gear(2), {});
    pad = {kRight, 0.0f, 0.0f};
    r.apply(pad, at(1010));
    CHECK_EQ(r.passed(), 0x0008);
    r.set_captured(0x0008); // the mod's menu is open
    pad = {kRight, 0.0f, 0.0f};
    r.apply(pad, at(1020));
    CHECK_EQ(r.passed(), 0);
    pad = {};
    r.apply(pad, at(1030));
    CHECK_EQ(r.passed(), 0);
}

TEST(buttons_can_be_filtered_without_touching_the_pedals) {
    PadRouter r;
    r.set_routing(true, in_gear(-1), hide(kXiB));
    Pad pad{kB | kX, 0.2f, 0.9f};
    CHECK(r.apply_buttons(pad, at(1000)) == Result::Routed);
    CHECK_EQ(pad.buttons, kX);
    CHECK_NEAR(pad.left, 0.2f, 1e-6f);
    CHECK_NEAR(pad.right, 0.9f, 1e-6f);
}

TEST(buttons_made_of_other_keys_and_wheel_echoes) {
    PadRouter r;
    r.set_routing(true, in_gear(2), hide(0x8000)); // Y is the mod's, but F makes it too and is the game's
    Pad pad{0x0020 | kRight, 0.0f, 0.0f};
    r.apply(pad, {1000, false, &f_key, &dpad_right});
    CHECK_EQ(pad.buttons, 0x0020u);
}

// ---------- pedals that are keys, which the game reads itself ----------

namespace {
trans::DriveIntent by_key(bool reverse, float throttle, float brake) {
    trans::DriveIntent i;
    i.free_roll = i.pedals_known = i.keys = true;
    i.reverse = reverse;
    i.player_throttle = i.key_drive = throttle;
    i.player_brake = brake;
    return i;
}
}

TEST(the_brake_key_never_reverses) {
    // Stopped, the game turns S into full throttle backwards.
    const auto stopped = trans::apply_intent({-1.0f, 0.0f}, by_key(false, 0.0f, 1.0f));
    CHECK_NEAR(stopped.throttle, 0.0f, 1e-9f);
    CHECK_NEAR(stopped.brake, 1.0f, 1e-6f);
    const auto backwards = trans::apply_intent({-1.0f, 0.0f}, by_key(true, 0.0f, 1.0f));
    CHECK_NEAR(backwards.throttle, 0.0f, 1e-9f);
    CHECK_NEAR(backwards.brake, 1.0f, 1e-6f);
}

TEST(the_throttle_key_drives_in_the_selected_direction_as_far_as_it_is_eased) {
    CHECK_NEAR(trans::apply_intent({1.0f, 0.0f}, by_key(false, 0.4f, 0.0f)).throttle, 0.4f, 1e-6f);
    CHECK_NEAR(trans::apply_intent({1.0f, 0.0f}, by_key(true, 0.4f, 0.0f)).throttle, -0.4f, 1e-6f);
    CHECK_NEAR(trans::apply_intent({0.0f, 1.0f}, by_key(true, 1.0f, 0.0f)).throttle, -1.0f, 1e-6f); // against the roll
    CHECK_NEAR(trans::apply_intent({0.0f, 1.0f}, by_key(true, 1.0f, 0.0f)).brake, 0.0f, 1e-9f);
    // Taken away by the game, or stalled.
    CHECK(trans::apply_intent({0.0f, 0.0f}, by_key(false, 1.0f, 0.0f)).throttle <= trans::kThrottleTouch);
    CHECK(trans::apply_intent({1.0f, 0.0f}, by_key(false, 0.0f, 0.0f)).throttle <= trans::kThrottleTouch);
}

TEST(both_keys_at_a_standstill_only_spin_the_wheels_if_burnouts_are_on) {
    CHECK_NEAR(trans::key_drive(1.0f, 1.0f, true, false), 0.0f, 1e-9f);
    CHECK_NEAR(trans::key_drive(1.0f, 1.0f, true, true), 1.0f, 1e-6f);
    CHECK_NEAR(trans::key_drive(1.0f, 1.0f, false, false), 1.0f, 1e-6f);
    CHECK_NEAR(trans::key_drive(1.0f, 0.0f, true, false), 1.0f, 1e-6f);
}

TEST(pengvin_stage_is_read_and_kept_in_range) {
    CHECK_EQ(parse_config("").pengvin_stage, kPengvinStages);
    CHECK_EQ(parse_config("[pengvin]\nstage = 3\n").pengvin_stage, 3);
    CHECK_EQ(parse_config("[pengvin]\nstage = 9\n").pengvin_stage, kPengvinStages);
    CHECK_EQ(parse_config("[pengvin]\nstage = 0\n").pengvin_stage, 1);
    CHECK(serialize_config(default_config()).find("[pengvin]") == std::string::npos); // nothing for Windows
}

TEST(pengvin_leaves_e_and_q_to_the_game) {
    use_native_keyboard();
    const auto text = serialize_config(default_config());
    const auto b = default_config().bindings;
    use_native_keyboard(false);
    CHECK_EQ(keys::format_list(b.shift_up), std::string("WHEEL_UP, PAD_B"));
    CHECK_EQ(keys::format_list(b.shift_down), std::string("WHEEL_DOWN, PAD_X"));
    CHECK(text.find("[pengvin]\nstage = 4") != std::string::npos);
    CHECK(keys::format_list(default_config().bindings.shift_up) != keys::format_list(b.shift_up));
}
