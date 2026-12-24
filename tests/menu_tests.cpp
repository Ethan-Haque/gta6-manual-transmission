#include "game/pause_gate.hpp"
#include "menu/menu.hpp"
#include "test.hpp"

using menu::Input;
using menu::Menu;

namespace {

constexpr float kFrame = 1.0f / 60.0f;
constexpr std::uint16_t kRb = 0x0200, kLb = 0x0100;

Input key(bool Input::*held) { Input i; i.*held = true; return i; }

// Press and let go.
Menu::Result tap(Menu& m, Config& c, const Input& i) {
    const auto r = m.update(i, kFrame, true, c);
    m.update({}, kFrame, true, c);
    return r;
}

Menu opened(Config& c) {
    Menu m;
    tap(m, c, key(&Input::open_key));
    return m;
}

Input combo() { Input i; i.pad = kRb | menu::kDown; i.open_combo = kRb | menu::kDown; return i; }

} // namespace

TEST(pause_needs_scripts_running_without_physics) {
    using game_state::is_paused;
    CHECK(is_paused({false, 0, 0}));       // no world yet
    CHECK(!is_paused({true, 16, 1}));
    CHECK(!is_paused({true, 400, 1}));     // a hitch: scripts stand still too
    CHECK(is_paused({true, 130, 8}));      // the pause menu
    CHECK(is_paused({true, 1500, 1}));     // loading
}

TEST(menu_opens_by_key_and_switches_manual_mode) {
    Config c = default_config();
    Menu m = opened(c);
    CHECK(m.is_open());
    CHECK(!c.enabled);
    CHECK(tap(m, c, key(&Input::select)).changed);
    CHECK(c.enabled);
    tap(m, c, key(&Input::left));
    CHECK(!c.enabled);
    tap(m, c, key(&Input::open_key));
    CHECK(!m.is_open());
}

TEST(menu_does_not_open_and_closes_in_the_pause_menu) {
    Config c = default_config();
    Menu m;
    m.update(key(&Input::open_key), kFrame, false, c);
    CHECK(!m.is_open());
    m.update(key(&Input::open_key), kFrame, true, c); // still held: not a new press
    CHECK(!m.is_open());
    m = opened(c);
    m.update({}, kFrame, false, c);
    CHECK(!m.is_open());
    CHECK_EQ(m.captured(), 0);
}

TEST(menu_combo_must_be_held_and_does_not_move_the_cursor) {
    Config c = default_config();
    Menu m;
    m.update(combo(), kFrame, true, c);
    CHECK(!m.is_open());
    CHECK(m.captured() & menu::kDown); // the game never sees the combo
    for (int i = 0; i < 90; ++i) m.update(combo(), kFrame, true, c);
    CHECK(m.is_open());                // and it does not close again while held
    CHECK_EQ(m.view(c).cursor, 0);
    CHECK(m.view(c).pad);
}

TEST(menu_pages_open_and_go_back) {
    Config c = default_config();
    Menu m = opened(c);
    for (int i = 0; i < 4; ++i) tap(m, c, key(&Input::down));
    tap(m, c, key(&Input::select));
    CHECK(m.view(c).title == "Driving Feel");
    CHECK_EQ(m.view(c).depth, 1);
    const float before = c.clutch_button_time;
    tap(m, c, key(&Input::right));
    CHECK_NEAR(c.clutch_button_time, before + 0.05f, 1e-5f);
    CHECK(!tap(m, c, key(&Input::select)).changed); // select does nothing on a slider
    tap(m, c, key(&Input::up));                     // wraps to the reset
    CHECK(!tap(m, c, key(&Input::right)).changed);
    CHECK(tap(m, c, key(&Input::select)).changed);
    CHECK_NEAR(c.clutch_button_time, Config{}.clutch_button_time, 1e-5f);
    tap(m, c, key(&Input::back));
    CHECK_EQ(m.view(c).cursor, 4);                  // back where the player was
    tap(m, c, key(&Input::back));
    CHECK(!m.is_open());
}

TEST(menu_sliders_stop_at_their_ends_and_repeat_when_held) {
    Config c = default_config();
    Menu m = opened(c);
    for (int i = 0; i < 4; ++i) tap(m, c, key(&Input::down));
    tap(m, c, key(&Input::select));
    for (int i = 0; i < 300; ++i) m.update(key(&Input::right), kFrame, true, c);
    CHECK_NEAR(c.clutch_button_time, 0.5f, 1e-5f);
    for (int i = 0; i < 300; ++i) m.update(key(&Input::left), kFrame, true, c);
    CHECK_NEAR(c.clutch_button_time, 0.0f, 1e-5f);
}

TEST(menu_has_the_downshift_settings) {
    Config c = default_config();
    Menu m = opened(c);
    for (int i = 0; i < 4; ++i) tap(m, c, key(&Input::down));
    tap(m, c, key(&Input::select));
    while (m.view(c).cursor < 5) tap(m, c, key(&Input::down));
    CHECK(m.view(c).rows[5].label == "Downshift Drag");
    tap(m, c, key(&Input::right));
    CHECK_NEAR(c.downshift_time, 0.45f, 1e-5f);
    tap(m, c, key(&Input::down));
    CHECK(m.view(c).rows[6].label == "Drift Momentum");
    tap(m, c, key(&Input::right));
    CHECK_NEAR(c.drift_momentum, 0.6f, 1e-5f);
    tap(m, c, key(&Input::up));
    while (m.view(c).cursor > 0) tap(m, c, key(&Input::up));
    tap(m, c, key(&Input::up)); // the reset
    tap(m, c, key(&Input::select));
    CHECK_NEAR(c.downshift_time, Config{}.downshift_time, 1e-5f);
    CHECK_NEAR(c.drift_momentum, Config{}.drift_momentum, 1e-5f);
    tap(m, c, key(&Input::back));
    tap(m, c, key(&Input::down));
    tap(m, c, key(&Input::select));
    tap(m, c, key(&Input::up)); // the last one on the gauge page
    CHECK(tap(m, c, key(&Input::select)).changed);
    CHECK(!c.hud.shift_notice);
}

TEST(menu_keeps_the_closing_button_until_it_is_let_go) {
    Config c = default_config();
    Menu m;
    for (int i = 0; i < 30; ++i) m.update(combo(), kFrame, true, c);
    m.update({}, kFrame, true, c);
    CHECK(m.captured() & menu::kB);
    CHECK(!(m.captured() & kLb)); // the clutch still works with the menu open
    Input b;
    b.pad = menu::kB;
    m.update(b, kFrame, true, c);
    CHECK(!m.is_open());
    CHECK(m.captured() & menu::kB); // or it would shift up
    m.update({}, kFrame, true, c);
    CHECK_EQ(m.captured(), 0);
}

TEST(menu_by_keyboard_leaves_driving_keys_alone) {
    Config c = default_config();
    Menu m = opened(c);
    Input shift;
    shift.pad = menu::kA; // the runner's virtual pad: Left Shift is A
    CHECK(!m.update(shift, kFrame, true, c).changed);
    CHECK(!(m.captured() & menu::kA));
    CHECK(m.captured() & menu::kDown); // arrows would open the phone
}

TEST(menu_shows_the_developer_panel_only_when_asked) {
    Config c = default_config();
    const auto rows = opened(c).view(c).rows.size();
    c.developer_tools = true;
    Menu m = opened(c);
    CHECK_EQ(m.view(c).rows.size(), rows + 1);
    tap(m, c, key(&Input::up));
    CHECK(tap(m, c, key(&Input::select)).toggle_panel);
    CHECK(!m.is_open());
}
