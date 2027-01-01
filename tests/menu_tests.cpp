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

// The row with this label, an empty one if the page has none.
menu::Row row(const Menu& m, const Config& c, const std::string& label, const mod::DebugState& s = {}) {
    for (const auto& r : m.view(c, s).rows) if (r.label == label) return r;
    return {};
}

// Moves the cursor there.
void to(Menu& m, Config& c, const std::string& label) {
    for (std::size_t i = 0; i < m.view(c).rows.size(); ++i) {
        const auto v = m.view(c);
        if (v.rows[static_cast<std::size_t>(v.cursor)].label == label) return;
        tap(m, c, key(&Input::down));
    }
    CHECK(!"no such row");
}

// The menu on the page behind these rows.
Menu on_page(Config& c, std::initializer_list<const char*> path) {
    Menu m = opened(c);
    for (const char* label : path) { to(m, c, label); tap(m, c, key(&Input::select)); }
    return m;
}

constexpr std::uint16_t kView = 0x0020, kStart = 0x0010;
Input combo() { Input i; i.pad = kView | kStart; i.open_combo = i.pad; i.layer = kView; return i; }
Input own_combo() { Input i; i.pad = kRb | menu::kDown; i.open_combo = i.pad; i.layer = kView; return i; } // set in mt.ini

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
    CHECK(c.enabled); // from the first start
    CHECK(tap(m, c, key(&Input::select)).changed);
    CHECK(!c.enabled);
    tap(m, c, key(&Input::left));
    CHECK(c.enabled);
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
    m.update(own_combo(), kFrame, true, c);
    CHECK(!m.is_open());
    CHECK(m.captured() & menu::kDown);
    for (int i = 0; i < 90; ++i) m.update(own_combo(), kFrame, true, c);
    CHECK(m.is_open());                // and it does not close again while held
    CHECK_EQ(m.view(c).cursor, 0);
    CHECK(m.view(c).pad);
}

TEST(menu_opens_at_once_with_view) {
    Config c = default_config();
    Menu m;
    for (int i = 0; i < 90; ++i) {
        m.update(combo(), kFrame, true, c);
        CHECK(m.is_open());
    }
    CHECK(m.view(c).pad);
    m.update({}, kFrame, true, c);
    m.update(combo(), kFrame, true, c);
    CHECK(!m.is_open());
}

TEST(menu_pages_open_and_go_back) {
    Config c = default_config();
    Menu m = on_page(c, {"Driving Feel"});
    CHECK(m.view(c).title == "Driving Feel: Controller");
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
    const auto v = m.view(c);
    CHECK(v.rows[static_cast<std::size_t>(v.cursor)].label == "Driving Feel"); // back where the player was
    tap(m, c, key(&Input::back));
    CHECK(!m.is_open());
}

TEST(menu_sliders_stop_at_their_ends_and_repeat_when_held) {
    Config c = default_config();
    Menu m = on_page(c, {"Driving Feel"});
    for (int i = 0; i < 300; ++i) m.update(key(&Input::right), kFrame, true, c);
    CHECK_NEAR(c.clutch_button_time, 0.5f, 1e-5f);
    for (int i = 0; i < 300; ++i) m.update(key(&Input::left), kFrame, true, c);
    CHECK_NEAR(c.clutch_button_time, 0.0f, 1e-5f);
}

TEST(menu_pages_fit_the_screen_without_scrolling) {
    use_native_keyboard(); // has the most rows
    Config c = default_config();
    c.developer_tools = true;
    CHECK(opened(c).view(c).rows.size() <= 11); // so many fit at 1080p
    for (const char* page : {"Assists", "Driving Feel", "Cars and Engine", "Gauge", "Controls", "How to Drive", "Updates and Feedback"}) {
        const auto v = on_page(c, {page}).view(c);
        CHECK_EQ(v.depth, 1);
        CHECK(v.rows.size() <= 11);
        for (const auto& r : v.rows) CHECK(!r.help.empty());
    }
    CHECK_EQ(on_page(c, {"Controls", "Gear Keys"}).view(c).depth, 2);
    CHECK_EQ(on_page(c, {"Controls", "Controller Options"}).view(c).depth, 2);
    use_native_keyboard(false);
}

TEST(menu_changes_the_cars_and_the_gauge) {
    Config c = default_config();
    Menu m = on_page(c, {"Driving Feel"});
    to(m, c, "Downshift Drag Time");
    tap(m, c, key(&Input::right));
    CHECK_NEAR(c.downshift_time, 0.2f, 1e-5f);
    m = on_page(c, {"Cars and Engine"});
    to(m, c, "Drift Momentum");
    tap(m, c, key(&Input::right));
    CHECK_NEAR(c.drift_momentum, 0.6f, 1e-5f);
    to(m, c, "Engine Braking");
    tap(m, c, key(&Input::right));
    CHECK_NEAR(c.engine_braking, 1.1f, 1e-5f);
    to(m, c, "Reset This Page");
    tap(m, c, key(&Input::select));
    CHECK_NEAR(c.drift_momentum, Config{}.drift_momentum, 1e-5f);
    CHECK_NEAR(c.engine_braking, Config{}.engine_braking, 1e-5f);
    CHECK_NEAR(c.downshift_time, 0.2f, 1e-5f); // of another page

    m = on_page(c, {"Gauge"});
    to(m, c, "Style");
    CHECK(row(m, c, "Style").value == "Auto");
    tap(m, c, key(&Input::left));
    CHECK(c.hud.look == GaugeLook::Minimal);
    tap(m, c, key(&Input::right));
    tap(m, c, key(&Input::right));
    CHECK(c.hud.look == GaugeLook::Modern);
    CHECK(row(m, c, "Style").value == "Modern");
    to(m, c, "Game Menus");
    CHECK(row(m, c, "Game Menus").value == "Auto");
    tap(m, c, key(&Input::left));
    CHECK(c.hud.game_menus == GameMenus::Centred);
    tap(m, c, key(&Input::left));
    CHECK(row(m, c, "Game Menus").value == "Screen edge");
    tap(m, c, key(&Input::reset));
    CHECK(c.hud.game_menus == GameMenus::Auto);
    to(m, c, "Shift Feedback");
    CHECK(tap(m, c, key(&Input::select)).changed);
    CHECK(!c.hud.shift_notice);
    to(m, c, "Show Inputs");
    CHECK(tap(m, c, key(&Input::select)).changed);
    CHECK(c.hud.inputs);
}

TEST(one_button_puts_a_setting_back) {
    Config c = default_config();
    Menu m = on_page(c, {"Driving Feel"});
    CHECK(row(m, c, "Clutch Release Time").reset.empty()); // it is the default already
    CHECK(!tap(m, c, key(&Input::reset)).changed);
    tap(m, c, key(&Input::right));
    CHECK(row(m, c, "Clutch Release Time").reset == "DEFAULT");
    CHECK(tap(m, c, key(&Input::reset)).changed);
    CHECK_NEAR(c.clutch_button_time, Config{}.clutch_button_time, 1e-5f);

    c.hud.x = 0.3f;
    c.hud.look = GaugeLook::Modern;
    m = on_page(c, {"Gauge"});
    to(m, c, "Position");
    tap(m, c, key(&Input::reset));
    CHECK_NEAR(c.hud.x, Config{}.hud.x, 1e-5f);
    CHECK(c.hud.look == GaugeLook::Modern); // only the row it is on

    Input x; // the controller's
    x.pad = menu::kX;
    Input down;
    down.pad = menu::kUp;
    tap(m, c, down);
    while (m.view(c).rows[static_cast<std::size_t>(m.view(c).cursor)].label != "Style") tap(m, c, down);
    CHECK(tap(m, c, x).changed);
    CHECK(c.hud.look == GaugeLook::Auto);
}

TEST(menu_tells_what_each_button_does) {
    Config c = default_config();
    Menu m = opened(c);
    CHECK(row(m, c, "Manual Mode").adjustable && row(m, c, "Manual Mode").press.empty());
    to(m, c, "Controls");
    CHECK(row(m, c, "Controls").press == "OPEN");
    CHECK(row(m, c, "Controls").reset.empty());
    tap(m, c, key(&Input::select));
    CHECK(row(m, c, "Shift Up").press == "REBIND");
    CHECK(row(m, c, "Shift Up").reset == "CLEAR");
    to(m, c, "Reset Controls");
    CHECK(row(m, c, "Reset Controls").press == "SELECT" && !row(m, c, "Reset Controls").adjustable);
    m = on_page(c, {"Updates and Feedback"});
    CHECK(row(m, c, "Version").press.empty());
}

TEST(menu_says_why_a_setting_has_no_effect) {
    Config c = default_config();
    Menu m = on_page(c, {"Assists"});
    CHECK(!row(m, c, "Stalling").dim);
    c.gearbox.auto_clutch = true;
    CHECK(row(m, c, "Stalling").dim);
    CHECK(row(m, c, "Stalling").help.rfind("Only with the manual clutch. ", 0) == 0);
    c.gearbox.auto_clutch = false;
    c.gearbox.stalling = false;
    CHECK(row(m, c, "Launch Assist").help.rfind("Only with Stalling on. ", 0) == 0);
    CHECK(!row(m, c, "Clutchless Shifts").dim);
    c.enabled = false;
    CHECK(row(m, c, "Clutchless Shifts").help.rfind("Manual Mode is off. ", 0) == 0);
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

namespace {

using Kind = menu::MenuAction::Kind;

Config dev_config() { Config c = default_config(); c.developer_tools = true; return c; }

Input dev_combo() { Input i; i.pad = kView | menu::kY; i.open_dev_combo = i.pad; i.layer = kView; return i; }

Menu::Result tap(Menu& m, Config& c, const mod::DebugState& s, bool Input::*held) {
    const auto r = m.update(key(held), kFrame, true, c, s);
    m.update({}, kFrame, true, c, s);
    return r;
}

// Moves to the row with this label; false when the page has none.
bool go(Menu& m, Config& c, const mod::DebugState& s, const char* label) {
    for (std::size_t i = 0; i < m.view(c, s).rows.size(); ++i) {
        const auto v = m.view(c, s);
        if (v.rows[static_cast<std::size_t>(v.cursor)].label == label) return true;
        tap(m, c, s, &Input::down);
    }
    return false;
}

Menu::Result pick(Menu& m, Config& c, const mod::DebugState& s, const char* label) {
    CHECK(go(m, c, s, label));
    return tap(m, c, s, &Input::select);
}

Menu dev_opened(Config& c, const mod::DebugState& s) {
    Menu m;
    tap(m, c, s, &Input::open_dev_key);
    return m;
}

mod::DebugState in_car() { mod::DebugState s; s.vehicle_object = 0x1000; return s; }

bool is(const Menu::Result& r, Kind kind) { return r.action && r.action->kind == kind; }

} // namespace

TEST(menu_shows_the_developer_pages_only_when_asked) {
    Config c = default_config();
    const auto rows = opened(c).view(c).rows.size();
    Menu closed;
    for (int i = 0; i < 30; ++i) closed.update(dev_combo(), kFrame, true, c);
    CHECK(!closed.is_open());
    CHECK_EQ(closed.captured(), 0); // the game's own buttons
    tap(closed, c, key(&Input::open_dev_key));
    CHECK(!closed.is_open());

    c.developer_tools = true;
    Menu m = opened(c);
    CHECK_EQ(m.view(c).rows.size(), rows + 1);
    tap(m, c, key(&Input::up));
    tap(m, c, key(&Input::select));
    CHECK(m.view(c).title == "Developer");
    c.developer_tools = false; // mt.ini was reloaded
    m.update({}, kFrame, true, c);
    CHECK(m.view(c).title == "Manual Transmission");
}

TEST(menu_developer_combo_opens_its_page) {
    Config c = dev_config();
    Menu m;
    m.update(dev_combo(), kFrame, true, c);
    CHECK(m.is_open());
    CHECK(m.captured() & menu::kY);
    for (int i = 0; i < 90; ++i) m.update(dev_combo(), kFrame, true, c);
    CHECK(m.view(c).title == "Developer");
    CHECK_EQ(m.view(c).cursor, 0);
    CHECK(m.view(c).pad);
    m.update({}, kFrame, true, c);
    Input b;
    b.pad = menu::kB;
    m.update(b, kFrame, true, c);
    const auto v = m.view(c);
    CHECK(v.title == "Manual Transmission");
    CHECK(v.rows[static_cast<std::size_t>(v.cursor)].label == "Developer");
    m.update({}, kFrame, true, c);
    for (int i = 0; i < 30; ++i) m.update(dev_combo(), kFrame, true, c); // from the menu too
    CHECK(m.view(c).title == "Developer");
    m.update({}, kFrame, true, c);
    for (int i = 0; i < 30; ++i) m.update(dev_combo(), kFrame, true, c);
    CHECK(!m.is_open());
}

TEST(menu_developer_tests_need_a_car_and_close_the_menu) {
    Config c = dev_config();
    mod::DebugState s;
    Menu m = dev_opened(c, s);
    CHECK(!pick(m, c, s, "Record 30 s").action);
    CHECK(m.is_open());
    s = in_car();
    CHECK(!tap(m, c, s, &Input::right).action); // only select starts it
    CHECK(is(tap(m, c, s, &Input::select), Kind::Record));
    CHECK(!m.is_open());
    mod::DebugState on_foot;
    m = dev_opened(c, on_foot);
    CHECK(is(pick(m, c, on_foot, "Rumble Test"), Kind::RumbleTest));
    CHECK(!m.is_open());
    s.test_status = "Recording";
    m = dev_opened(c, s);
    CHECK(is(pick(m, c, s, "Stop"), Kind::StopTest));
    CHECK(m.is_open());
    CHECK(is(pick(m, c, s, "Reload mt.ini"), Kind::ReloadSettings));
}

TEST(menu_automap_applies_only_when_ready) {
    Config c = dev_config();
    auto s = in_car();
    Menu m = dev_opened(c, s);
    pick(m, c, s, "Auto-Map");
    CHECK(is(tap(m, c, s, &Input::select), Kind::AutomapStart));
    CHECK(!m.is_open());
    s.automap_active = true;
    m = dev_opened(c, s);
    pick(m, c, s, "Auto-Map");
    CHECK(!pick(m, c, s, "Apply").action);
    CHECK(!pick(m, c, s, "Apply Anyway").action);
    s.automap.gear = re::AutomapPick{};
    CHECK(is(tap(m, c, s, &Input::select), Kind::AutomapApply));
    s.automap.ready_to_apply = true;
    CHECK(is(pick(m, c, s, "Apply"), Kind::AutomapApply));
    CHECK(is(pick(m, c, s, "Cancel"), Kind::AutomapStop));
}

TEST(menu_scanner_filters_with_its_own_values) {
    Config c = dev_config();
    auto s = in_car();
    Menu m = dev_opened(c, s);
    pick(m, c, s, "Value Scanner");
    CHECK(!go(m, c, s, "Changed")); // nothing to filter yet
    CHECK(go(m, c, s, "Type"));
    tap(m, c, s, &Input::right);    // f32 wraps to u8
    const auto start = pick(m, c, s, "New Scan");
    CHECK(is(start, Kind::ScanStart));
    CHECK(start.action && start.action->type == ValueType::U8);
    s.scan_active = true;
    CHECK(go(m, c, s, "Value A"));
    tap(m, c, s, &Input::right);
    const auto equal = pick(m, c, s, "Equal to A");
    CHECK(is(equal, Kind::ScanFilter));
    CHECK(equal.action && equal.action->filter == re::Filter::Equal);
    CHECK(equal.action && equal.action->a == 2.0);
}

TEST(menu_candidates_can_be_frozen_and_assigned) {
    Config c = dev_config();
    auto s = in_car();
    s.scan_active = true;
    for (std::uint32_t i = 0; i < 5; ++i) s.candidates.push_back({{false, 16, 0x60 + i * 4, ValueType::F32}, 0.5});
    s.scan_count = 5;
    Menu m = dev_opened(c, s);
    pick(m, c, s, "Value Scanner");
    CHECK(!m.shows_candidates());
    pick(m, c, s, "Candidates");
    CHECK(m.shows_candidates());
    for (int i = 0; i < 4; ++i) tap(m, c, s, &Input::down);
    s.candidates.resize(2); // the list got shorter under the cursor
    s.scan_count = 2;
    CHECK_EQ(m.view(c, s).cursor, 1);
    tap(m, c, s, &Input::select);
    const auto spec = s.candidates[1].spec;
    const auto freeze = pick(m, c, s, "Freeze");
    CHECK(is(freeze, Kind::Freeze));
    CHECK(freeze.action && freeze.action->spec == spec && freeze.action->a == 0.5);
    s.freezes.push_back({spec, 0.5});
    const auto more = tap(m, c, s, &Input::right);
    CHECK(is(more, Kind::Freeze));
    CHECK(more.action && more.action->a == 1.5);
    CHECK(is(tap(m, c, s, &Input::select), Kind::Unfreeze));
    const auto assign = pick(m, c, s, "Use as RPM");
    CHECK(is(assign, Kind::AssignField));
    CHECK(assign.action && assign.action->field == mod::Field::Rpm && assign.action->spec == spec);
}

TEST(menu_fields_can_be_cleared) {
    Config c = dev_config();
    auto s = in_car();
    s.field_specs[1] = "c16+0xDC:u8";
    Menu m = dev_opened(c, s);
    pick(m, c, s, "Drivetrain Fields");
    pick(m, c, s, "Next Gear");
    const auto clear = pick(m, c, s, "Clear");
    CHECK(is(clear, Kind::ClearField));
    CHECK(clear.action && clear.action->field == mod::Field::NextGear);
}

namespace {
Menu on_controls(Config& c, const char* label) {
    Menu m = on_page(c, {"Controls"});
    to(m, c, label);
    return m;
}

Input holding(const char* names) {
    Input in;
    in.held = keys::parse_list(names);
    for (const auto& b : in.held) if (b.kind == keys::Kind::PadButton) in.pad |= b.code;
    return in;
}

// Holds these for a while, then lets go; true if a setting changed.
bool press(Menu& m, Config& c, const Input& in, int frames = 10) {
    bool changed = false;
    for (int i = 0; i < frames; ++i) changed |= m.update(in, kFrame, true, c).changed;
    changed |= m.update({}, kFrame, true, c).changed;
    changed |= m.update({}, kFrame, true, c).changed;
    return changed;
}

std::string list(const std::vector<keys::Binding>& b) { return keys::format_list(b); }
} // namespace

TEST(controls_can_be_bound_per_device) {
    Config c = default_config();
    Menu m = on_controls(c, "Shift Up");
    tap(m, c, key(&Input::select));
    CHECK(m.listening());
    CHECK_EQ(m.captured(), 0xFFFF);
    CHECK(m.view(c).rows[0].value == "Press a key or button");
    CHECK(m.view(c).listening);
    m.update({}, kFrame, true, c);
    CHECK(press(m, c, holding("T")));
    CHECK(!m.listening());
    CHECK(list(c.bindings.shift_up) == "T, WHEEL_UP, PAD_B"); // the button stays
    tap(m, c, key(&Input::select));
    m.update({}, kFrame, true, c);
    CHECK(press(m, c, holding("PAD_Y")));
    CHECK(list(c.bindings.shift_up) == "T, WHEEL_UP, PAD_Y");
    CHECK(m.is_open());
}

TEST(a_new_binding_is_taken_from_other_actions) {
    Config c = default_config();
    Menu m = on_controls(c, "Shift Up");
    tap(m, c, key(&Input::select));
    m.update({}, kFrame, true, c);
    CHECK(press(m, c, holding("LSHIFT"))); // the clutch
    CHECK(list(c.bindings.shift_up) == "LSHIFT, WHEEL_UP, PAD_B");
    CHECK(list(c.bindings.clutch) == "PAD_LB");
    CHECK(m.view(c).rows[0].help == "Taken from Clutch.");
}

TEST(the_mouse_is_a_device_of_its_own) {
    Config c = default_config();
    Menu m = on_controls(c, "Shift Up");
    tap(m, c, key(&Input::select));
    m.update({}, kFrame, true, c);
    CHECK(press(m, c, holding("MOUSE5"), 1) || press(m, c, {}));
    CHECK(list(c.bindings.shift_up) == "E, MOUSE5, PAD_B");
    Menu clutch = on_controls(c, "Clutch");
    tap(clutch, c, key(&Input::select));
    clutch.update({}, kFrame, true, c);
    CHECK(!press(clutch, c, holding("WHEEL_UP"), 1) && !press(clutch, c, {}));
    CHECK(list(c.bindings.clutch) == "LSHIFT, PAD_LB");
}

TEST(binding_prefers_the_key_over_the_button_made_of_it) {
    Config c = default_config();
    Menu m = on_controls(c, "Shift Up");
    tap(m, c, key(&Input::select));
    m.update({}, kFrame, true, c);
    m.update(holding("PAD_Y"), kFrame, true, c); // comes a frame earlier
    CHECK(press(m, c, holding("PAD_Y, G")));
    CHECK(list(c.bindings.shift_up) == "G, WHEEL_UP, PAD_B");
}

TEST(binding_can_be_cancelled_times_out_and_refuses_menu_keys) {
    for (const char* name : {"BACKSPACE", "UP", "DELETE", "F4", "W", "PAD_RT", "PAD_START", "PAD_BACK"}) {
        Config c = default_config();
        Menu m = on_controls(c, "Shift Up");
        tap(m, c, key(&Input::select));
        m.update({}, kFrame, true, c);
        CHECK(!press(m, c, holding(name)));
        CHECK(!m.listening());
        CHECK(m.is_open());
        CHECK(list(c.bindings.shift_up) == "E, WHEEL_UP, PAD_B");
    }
    Config c = default_config();
    Menu m = on_controls(c, "Shift Up");
    tap(m, c, key(&Input::select));
    for (int i = 0; i < 6 * 60; ++i) m.update({}, kFrame, true, c);
    CHECK(!m.listening());
    tap(m, c, key(&Input::select));
    m.update({}, kFrame, false, c); // the pause menu
    CHECK(!m.listening());
}

TEST(controls_show_the_device_in_use_and_can_be_cleared_for_it) {
    Config c = default_config();
    Menu m = on_controls(c, "Shift Up");
    CHECK(m.view(c).title == "Controls: Controller");
    CHECK(row(m, c, "Shift Up").value == "B");
    CHECK(row(m, c, "Neutral").value == "Not set"); // not the keyboard's
    use_device(c, true);
    CHECK(m.view(c).title == "Controls: Keyboard");
    CHECK(row(m, c, "Shift Up").value == "E  /  Wheel up");
    CHECK(tap(m, c, key(&Input::reset)).changed);
    CHECK(list(c.bindings.shift_up) == "PAD_B");
    CHECK(row(m, c, "Shift Up").reset.empty());
    CHECK(!tap(m, c, key(&Input::reset)).changed);
}

TEST(controller_options_tell_how_to_reach_the_games_buttons) {
    Config c = default_config();
    Menu m = on_page(c, {"Controls", "Controller Options"});
    CHECK(m.view(c).rows.back().value == "Hold View");
    to(m, c, "Game Buttons");
    CHECK(!tap(m, c, key(&Input::select)).changed);
    CHECK(!tap(m, c, key(&Input::right)).changed);
    CHECK(!m.listening());
}

TEST(a_playstation_controller_has_its_own_button_names) {
    Config c = default_config();
    Menu m = on_page(c, {"Controls", "Controller Options"});
    to(m, c, "Button Names");
    CHECK(row(m, c, "Button Names").value == "Auto");
    tap(m, c, key(&Input::left));
    CHECK(c.button_names == ButtonNames::PlayStation);
    CHECK(parse_config(serialize_config(c)).button_names == ButtonNames::PlayStation);
    keys::use_playstation_names(true);
    const Menu controls = on_page(c, {"Controls"});
    CHECK(row(controls, c, "Shift Up").value == "Circle");
    CHECK(row(controls, c, "Clutch").value == "L1");
    CHECK(row(controls, c, "Clutch").glyphs == "[PAD_LB]");
    CHECK(m.view(c).rows.back().glyphs == "Hold [PAD_BACK]");
    CHECK(m.view(c).rows.back().value == "Hold Create");
    CHECK(m.view(c).rows.back().help.find("L1 for the weapons") != std::string::npos);
    CHECK(keys::display_list(c.bindings.open_menu_pad, " + ") == "Create + Triangle");
    CHECK(list(c.bindings.shift_up) == "E, WHEEL_UP, PAD_B"); // the file keeps its names
    keys::use_playstation_names(false);
    CHECK(row(controls, c, "Clutch").value == "LB");
}

TEST(how_to_drive_shows_the_keys_in_use_and_starts_the_lesson) {
    Config c = default_config();
    c.lesson = false;
    Menu m = on_page(c, {"How to Drive"});
    CHECK(m.view(c).title == "How to Drive");
    CHECK(tap(m, c, key(&Input::select)).changed);
    CHECK(c.lesson);
    CHECK(m.view(c).rows[1].value == "LB");
    use_device(c, true);
    CHECK(m.view(c).rows[1].value == "Left Shift");
    c.bindings.clutch = keys::parse_list("C, PAD_LB");
    CHECK(m.view(c).rows[1].value == "C");
    CHECK(m.view(c).rows[3].value == "E or Wheel up");
    const auto rows = m.view(c).rows.size();
    tap(m, c, key(&Input::down));
    CHECK(!tap(m, c, key(&Input::select)).changed); // only tells
    c.gearbox.auto_clutch = true;
    CHECK_EQ(m.view(c).rows.size(), rows - 3); // no clutch, no stopping with it, no dead engine
}

TEST(gears_get_their_own_keys_and_controls_can_be_reset) {
    Config c = default_config();
    Menu m = on_page(c, {"Controls", "Gear Keys"});
    CHECK(m.view(c).title == "Gear Keys");
    for (int i = 0; i < 3; ++i) tap(m, c, key(&Input::down));
    CHECK(m.view(c).rows[3].label == "Gear 3");
    tap(m, c, key(&Input::select));
    m.update({}, kFrame, true, c);
    CHECK(press(m, c, holding("Z"))); // was neutral
    CHECK(list(c.bindings.gears[3]) == "Z");
    CHECK(c.bindings.neutral.empty());
    const auto saved = parse_config(serialize_config(c));
    CHECK(saved.bindings.gears == c.bindings.gears);
    tap(m, c, key(&Input::back));
    to(m, c, "Reset Controls");
    CHECK(tap(m, c, key(&Input::select)).changed);
    CHECK(c.bindings.gears[3].empty());
    CHECK(list(c.bindings.neutral) == "Z");
}

TEST(each_device_has_its_own_preset) {
    Config c = default_config();
    Menu m = opened(c);
    to(m, c, "Difficulty");
    CHECK(row(m, c, "Difficulty").value == "Easy");
    tap(m, c, key(&Input::right)); // the controller's
    CHECK(row(m, c, "Difficulty").value == "Hardcore");
    use_device(c, true);
    CHECK(row(m, c, "Difficulty").value == "Easy");
    CHECK(c.launch_assist);
    use_device(c, false);
    CHECK(row(m, c, "Difficulty").value == "Hardcore");
}

TEST(presets_change_the_feel_and_nothing_else) {
    Config c = default_config();
    c.rumble = 0.9f;
    Menu m = opened(c);
    to(m, c, "Difficulty");
    CHECK(row(m, c, "Difficulty").value == "Easy"); // the defaults
    tap(m, c, key(&Input::right));
    CHECK(row(m, c, "Difficulty").value == "Hardcore");
    CHECK(!c.launch_assist && c.gearbox.clutchless_shifts && c.gearbox.lever_grind && !c.gearbox.straight_to_first);
    CHECK(c.flywheel > 3.0f * Config{}.flywheel);
    tap(m, c, key(&Input::right));
    CHECK(row(m, c, "Difficulty").value == "Easy");
    CHECK(c.launch_assist && !c.gearbox.clutchless_shifts && !c.gearbox.lever_grind && c.gearbox.straight_to_first);
    c.gearbox.straight_to_first = false;
    CHECK(row(m, c, "Difficulty").value == "Custom");
    c.gearbox.straight_to_first = true;
    c.gearbox.ignore_extra_tap = false; // no part of a preset
    CHECK(row(m, c, "Difficulty").value == "Easy");
    c.flywheel = 4.0f;
    CHECK(row(m, c, "Difficulty").value == "Custom");
    tap(m, c, key(&Input::left));
    CHECK(row(m, c, "Difficulty").value == "Hardcore");
    CHECK_NEAR(c.rumble, 0.9f, 1e-6f);
}

TEST(menu_offers_trigger_effects_only_where_they_reach_the_controller) {
    const auto offered = [] {
        Config c = default_config();
        return !row(on_page(c, {"Controls", "Controller Options"}), c, "Trigger Effects").label.empty();
    };
    CHECK(!offered());
    use_native_keyboard();
    CHECK(offered());
    use_native_keyboard(false);
}

TEST(menu_looks_for_updates_and_takes_feedback) {
    Config c = default_config();
    mod::DebugState s;
    s.version = "0.1.0";
    using Update = mod::UpdateState::Kind;
    const auto page = [&] {
        Menu m = opened(c);
        CHECK(!pick(m, c, s, "Updates and Feedback").action);
        return m;
    };
    Menu m = page();
    CHECK(row(m, c, "Version", s).value == "0.1.0");
    CHECK(is(pick(m, c, s, "Check for Updates"), Kind::CheckUpdate));
    CHECK(m.is_open()); // for the answer
    s.update.kind = Update::Checking;
    CHECK(!tap(m, c, s, &Input::select).action);
    CHECK(row(m, c, "Check for Updates", s).value == "Checking...");
    s.update.kind = Update::Failed;
    CHECK(row(m, c, "Check for Updates", s).value == "Could not check");
    CHECK(is(tap(m, c, s, &Input::select), Kind::CheckUpdate));
    s.update.kind = Update::Current;
    CHECK(row(m, c, "Check for Updates", s).value == "Up to date");
    s.update = {Update::Available, "0.2.0"};
    CHECK(row(opened(c), c, "Updates and Feedback", s).value == "New version");
    CHECK(is(pick(m, c, s, "Get Version 0.2.0"), Kind::GetUpdate));
    CHECK(!m.is_open());
    m = page();
    CHECK(pick(m, c, s, "Check Automatically").changed);
    CHECK(!c.check_updates);
    for (const auto& [label, kind] : {std::pair{"Report a Problem", Kind::ReportProblem}, {"Suggest an Idea", Kind::SuggestIdea},
             {"Open Log Folder", Kind::OpenLogFolder}}) {
        m = page();
        CHECK(is(pick(m, c, s, label), kind));
        CHECK(!m.is_open());
    }
}

TEST(the_throttle_as_start_button_points_to_start_with_gas) {
    Config c = default_config();
    Menu m = on_controls(c, "Start Engine");
    tap(m, c, key(&Input::select));
    m.update({}, kFrame, true, c);
    CHECK(!press(m, c, holding("PAD_RT")));
    CHECK(row(m, c, "Start Engine").help.find("Start with Gas") != std::string::npos);
    CHECK(list(c.bindings.engine_start) == list(default_config().bindings.engine_start));
    c.gearbox.stalling = false;
    m = on_page(c, {"Assists"});
    CHECK(row(m, c, "Start with Gas").dim);
    CHECK(!row(m, c, "Reverse to 1st").dim);
}
