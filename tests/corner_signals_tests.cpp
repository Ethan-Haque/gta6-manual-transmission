#include "input/corner_signals.hpp"
#include "test.hpp"

using input::CornerSignals;
using input::DpadHold;

namespace {
// Reads the same for a while, as the tick does. Returns the menus that are open then.
std::uint16_t hold(CornerSignals& s, DpadHold& d, const CornerSignals::Reading& r, float seconds) {
    std::uint16_t open = 0;
    for (float t = 0.0f; t < seconds; t += 0.01f) open = d.update(s.update(r), 0.01f);
    return open;
}
}

TEST(each_action_opens_its_menu) {
    CornerSignals s;
    CHECK_EQ(s.update({}), 0);
    CHECK_EQ(s.update({.phone = true}), DpadHold::kUp);
    CHECK_EQ(s.update({.hud = true}), DpadHold::kDown);
    CHECK_EQ(s.update({.character = true}), DpadHold::kRight);
    CHECK_EQ(s.update({.radio = true}), DpadHold::kLeft);
    CHECK_EQ(s.update({}), 0);
}

TEST(the_radio_stays_until_its_wheel_closes) {
    CornerSignals s;
    DpadHold d;
    CHECK_EQ(hold(s, d, {.radio = true}, 0.23f), DpadHold::kLeft);
    CHECK_EQ(hold(s, d, {.radio = true, .wheel_open = true}, 0.01f), DpadHold::kLeft);
    CHECK_EQ(hold(s, d, {.wheel_open = true}, 2.0f), DpadHold::kLeft); // the action is over long before
    CHECK_EQ(hold(s, d, {}, 0.01f), 0);
}

TEST(the_weapon_wheel_needs_as_much_room) { // no action read here tells of it, nor of a radio opened past its own
    CornerSignals s;
    DpadHold d;
    CHECK_EQ(hold(s, d, {.wheel_open = true}, 0.3f), DpadHold::kLeft);
    CHECK_EQ(hold(s, d, {}, 0.01f), 0);
}

TEST(the_characters_slow_time_too_and_need_less_room) {
    CornerSignals s;
    DpadHold d;
    CHECK_EQ(hold(s, d, {.character = true, .wheel_open = true}, 2.0f), DpadHold::kRight);
    CHECK_EQ(hold(s, d, {.wheel_open = true}, 0.02f), 0); // the time is slow for a moment longer
}

TEST(a_tap_for_an_indicator_opens_nothing) {
    CornerSignals s;
    DpadHold d;
    CHECK_EQ(hold(s, d, {.radio = true}, 0.15f), 0);
    CHECK_EQ(hold(s, d, {}, 0.1f), 0);
    CHECK_EQ(hold(s, d, {.character = true}, 0.15f), 0);
}
