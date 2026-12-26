#include "input/dpad_hold.hpp"
#include "test.hpp"

using input::DpadHold;

namespace {
constexpr std::uint16_t kUp = DpadHold::kUp, kDown = DpadHold::kDown, kLeft = DpadHold::kLeft, kRight = DpadHold::kRight;

std::uint16_t hold(DpadHold& d, std::uint16_t buttons, float seconds) {
    std::uint16_t open = 0;
    for (float t = 0.0f; t < seconds; t += 0.01f) open = d.update(buttons, 0.01f);
    return open;
}
}

TEST(a_tap_for_the_indicators_opens_no_menu) {
    for (const auto button : {kLeft, kRight}) {
        DpadHold d;
        for (int i = 0; i < 5; ++i) { // taps do not add up
            CHECK_EQ(hold(d, button, 0.15f), 0);
            CHECK_EQ(d.update(0, 0.01f), 0);
        }
    }
}

TEST(holding_left_or_right_opens_its_menu_until_let_go) {
    for (const auto button : {kLeft, kRight}) {
        DpadHold d;
        CHECK_EQ(hold(d, button, 0.3f), button);
        CHECK_EQ(d.open(), button);
        CHECK_EQ(d.update(0, 0.01f), 0);
        CHECK_EQ(d.open(), 0);
    }
}

TEST(from_left_to_right_the_hold_starts_anew) {
    DpadHold d;
    CHECK_EQ(hold(d, kLeft, 0.3f), kLeft);
    CHECK_EQ(hold(d, kRight, 0.15f), 0);
    CHECK_EQ(hold(d, kRight, 0.1f), kRight);
}

TEST(a_press_first_seen_in_a_long_frame_is_not_a_hold) {
    DpadHold d;
    CHECK_EQ(d.update(kLeft, 0.5f), 0);
}

TEST(up_and_down_open_at_once_and_other_buttons_do_not_count) {
    DpadHold d;
    CHECK_EQ(d.update(kUp, 0.01f), kUp);
    CHECK_EQ(d.update(kDown, 0.01f), kDown);
    CHECK_EQ(hold(d, 0x1000, 0.5f), 0);
}
