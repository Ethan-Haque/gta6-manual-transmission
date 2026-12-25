#include "input/view_layer.hpp"
#include "test.hpp"

using input::ViewLayer;

namespace {
constexpr std::uint16_t kView = 0x0020, kMenu = 0x0010, kY = 0x8000, kLb = 0x0100, kB = 0x2000;
constexpr ViewLayer::Setup kOn{true, kView, kMenu | kY}, kOff{false, kView, kMenu | kY};
}

TEST(a_tap_on_view_reaches_the_game_once_let_go) {
    ViewLayer l;
    CHECK_EQ(l.update(kView, 0, kOn, 1000).buttons, 0);
    CHECK_EQ(l.update(kView, 0, kOn, 1100).buttons, 0);
    CHECK_EQ(l.update(0, 0, kOn, 1200).buttons, kView);
    CHECK_EQ(l.update(0, 0, kOn, 1299).buttons, kView);
    CHECK_EQ(l.update(0, 0, kOn, 1300).buttons, 0);
}

TEST(a_long_or_used_view_is_not_a_tap) {
    ViewLayer l;
    l.update(kView, 0, kOn, 1000);
    CHECK_EQ(l.update(0, 0, kOn, 1400).buttons, 0);
    l.update(kView, 0, kOn, 2000);
    l.update(kView | kLb, 0, kOn, 2050);
    l.update(kView, 0, kOn, 2100);
    CHECK_EQ(l.update(0, 0, kOn, 2150).buttons, 0);
}

TEST(the_menus_combos_never_reach_the_game) {
    for (const auto partner : {kMenu, kY}) {
        ViewLayer l;
        CHECK_EQ(l.update(static_cast<std::uint16_t>(kView | partner), 0, kOn, 1000).buttons, 0); // both in one reading
        CHECK_EQ(l.layered(), partner);
        CHECK_EQ(l.update(partner, 0, kOn, 1050).buttons, 0); // View let go first
        CHECK_EQ(l.update(partner, 0, kOff, 1060).buttons, 0);
        CHECK_EQ(l.update(0, 0, kOn, 1070).buttons, 0);
        CHECK_EQ(l.update(partner, 0, kOn, 1080).buttons, partner); // alone it is the game's
    }
}

TEST(a_button_keeps_its_owner_until_it_is_let_go) {
    ViewLayer l;
    l.update(kView, 0, kOn, 1000);
    CHECK_EQ(l.update(kView | kLb, 0, kOn, 1100).owned, kLb);
    CHECK_EQ(l.update(kLb, 0, kOn, 1200).owned, kLb); // the weapon chooser stays open
    CHECK_EQ(l.layered(), kLb);
    l.update(0, 0, kOn, 1300);
    CHECK_EQ(l.update(kLb, 0, kOn, 1400).owned, 0);   // the clutch
    CHECK_EQ(l.update(kLb | kView, 0, kOn, 1500).owned, 0);
    CHECK_EQ(l.layered(), 0);
    CHECK_EQ(l.update(kLb | kView | kB, 0, kOn, 1600).owned, kB);
}

TEST(the_layer_starts_only_with_a_new_press_while_active) {
    ViewLayer l;
    CHECK_EQ(l.update(kView, 0, kOff, 1000).buttons, kView);
    CHECK_EQ(l.update(kView, 0, kOn, 1010).buttons, kView);
    CHECK_EQ(l.update(kView | kLb, 0, kOn, 1020).owned, 0);
    l.update(0, 0, kOn, 1030);
    CHECK_EQ(l.update(kView, 0, kOn, 1040).buttons, 0);
    CHECK_EQ(l.update(kView, 0, kOff, 1050).buttons, 0); // or the map would open
    CHECK_EQ(l.update(0, 0, kOff, 1060).buttons, 0);
}

TEST(view_from_the_keyboard_or_without_a_layer_is_the_games) {
    ViewLayer l;
    CHECK_EQ(l.update(kView, kView, kOn, 1000).buttons, kView);
    CHECK_EQ(l.update(kView | kMenu, kView, kOn, 1010).buttons, kView | kMenu);
    ViewLayer none;
    CHECK_EQ(none.update(kView | kMenu, 0, {true, 0, 0}, 1000).buttons, kView | kMenu);
}
