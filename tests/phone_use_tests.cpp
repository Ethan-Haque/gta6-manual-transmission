#include "input/phone_use.hpp"
#include "test.hpp"

using input::PhoneUse;

// The states are those of recorded calls.
TEST(the_phone_in_the_hand_has_the_buttons) {
    input::PhoneWatch w;
    CHECK(w.update(false, -1, 1000) == PhoneUse::Away);
    CHECK(w.update(true, 9, 1100) == PhoneUse::Screen);
    CHECK(w.update(true, 5, 1200) == PhoneUse::Screen);
}

TEST(the_button_that_dismisses_the_phone_does_not_shift) {
    input::PhoneWatch w;
    CHECK(w.update(true, 9, 1000) == PhoneUse::Screen);
    CHECK(w.update(true, -1, 1100) == PhoneUse::Screen);
    CHECK(w.update(true, -1, 1299) == PhoneUse::Screen);
    CHECK(w.update(true, -1, 1300) == PhoneUse::Away); // still being put away
}

TEST(a_call_leaves_the_buttons_to_driving) {
    input::PhoneWatch w;
    CHECK(w.update(true, 0, 1000) == PhoneUse::Call); // dials
    CHECK(w.update(true, 4, 2000) == PhoneUse::Call); // talks
    CHECK(w.update(true, -1, 2010) == PhoneUse::Away); // over
}

TEST(a_call_made_on_the_screen_waits_for_the_button_too) {
    input::PhoneWatch w;
    CHECK(w.update(true, 9, 1000) == PhoneUse::Screen);
    CHECK(w.update(true, 0, 1100) == PhoneUse::Screen);
    CHECK(w.update(true, 0, 1400) == PhoneUse::Call);
}
