#include "test.hpp"

#include "config.hpp"
#include "core/field_spec.hpp"
#include "core/ini.hpp"
#include "core/pattern.hpp"
#include "input/keys.hpp"

TEST(ini_sections_comments_and_types) {
    const auto doc = ini::Document::parse(
        "; comment\n[General]\nEnabled = yes\ncount = 0x10 ; inline\nratio=0.5\n# other\n[x]\nname = #1\n");
    CHECK(doc.get_bool("general", "enabled", false));
    CHECK_EQ(doc.get_int("GENERAL", "COUNT", 0), 16);
    CHECK_NEAR(doc.get_float("general", "ratio", 0), 0.5f, 1e-6f);
    CHECK(doc.get_or("x", "name", "") == "#1");
    CHECK_EQ(doc.get_int("general", "missing", 7), 7);
}

TEST(integers) {
    CHECK(ini::parse_integer("42") == 42);
    CHECK(ini::parse_integer("-0x10") == -16);
    CHECK(!ini::parse_integer("12abc"));
    CHECK(!ini::parse_integer(""));
}

TEST(pattern_parse_and_find) {
    const auto p = pattern::parse("48 8B ?? 05");
    CHECK(p.has_value());
    CHECK_EQ(p->size(), 4u);
    CHECK(!(*p)[2].has_value());
    CHECK(!pattern::parse("4"));
    CHECK(!pattern::parse("zz"));
    const std::uint8_t data[] = {0x00, 0x48, 0x8B, 0x77, 0x05, 0x48, 0x8B, 0x01, 0x05};
    const auto m = pattern::find(data, *p, 3);
    CHECK_EQ(m.count, 2u);
    CHECK_EQ(m.first, 1u);
}

TEST(field_spec_round_trip) {
    const auto e = parse_field_spec("e+0x7A0:u8");
    CHECK(e.has_value() && e->entity && e->offset == 0x7A0 && e->type == ValueType::U8);
    const auto c = parse_field_spec(" c18+64:f32 ");
    CHECK(c.has_value() && !c->entity && c->component == 18 && c->offset == 64 && c->type == ValueType::F32);
    CHECK(format_field_spec(*c) == "c18+0x40:f32");
    CHECK(parse_field_spec(format_field_spec(*e)) == e);
    CHECK(!parse_field_spec(""));
    CHECK(!parse_field_spec("x+1:u8"));
    CHECK(!parse_field_spec("e+1:double"));
    CHECK(!parse_field_spec("c999+1:u8"));
}

TEST(value_encoding) {
    std::uint8_t bytes[4]{};
    encode_value(ValueType::I8, -1, bytes);
    CHECK_EQ(bytes[0], 0xFF);
    CHECK_NEAR(decode_value(ValueType::I8, bytes), -1.0, 1e-9);
    encode_value(ValueType::F32, 0.25, bytes);
    CHECK_NEAR(decode_value(ValueType::F32, bytes), 0.25, 1e-9);
    encode_value(ValueType::U16, 2.6, bytes);
    CHECK_NEAR(decode_value(ValueType::U16, bytes), 3.0, 1e-9);
}

TEST(key_names) {
    CHECK(keys::parse_one("a") == (keys::Binding{keys::Kind::Key, 'A'}));
    CHECK(keys::parse_one("F9") == (keys::Binding{keys::Kind::Key, 0x78}));
    CHECK(keys::parse_one("lshift") == (keys::Binding{keys::Kind::Key, 0xA0}));
    CHECK(keys::parse_one("PAD_B") == (keys::Binding{keys::Kind::PadButton, 0x2000}));
    CHECK(keys::parse_one("PAD_LT")->kind == keys::Kind::PadLeftTrigger);
    CHECK(!keys::parse_one("F25"));
    std::vector<std::string> unknown;
    const auto list = keys::parse_list("Z, PAD_LB, bogus", &unknown);
    CHECK_EQ(list.size(), 2u);
    CHECK_EQ(unknown.size(), 1u);
    CHECK(keys::format_list(list) == "Z, PAD_LB");
}

TEST(config_defaults_survive_a_round_trip) {
    Config c = default_config();
    c.gearbox.auto_clutch = true;
    c.gearbox.stall_rpm = 0.2f;
    c.drivetrain.gear = parse_field_spec("c7+0x30:u8");
    c.drivetrain.rpm = parse_field_spec("e+0x8D4:f32");
    c.drivetrain.gear_copies = {*parse_field_spec("e+0x50:u8"), *parse_field_spec("c2+0x8:i32")};
    c.game.vehicle_resolver_rva = 0x1234;
    c.enabled = true;
    c.developer_tools = true;
    c.hud.mph = true;
    c.hud.look = GaugeLook::Classic;
    std::vector<std::string> warnings;
    const Config back = parse_config(serialize_config(c), &warnings);
    CHECK(warnings.empty());
    CHECK(back.gearbox.auto_clutch);
    CHECK_NEAR(back.gearbox.stall_rpm, 0.2f, 1e-6f);
    CHECK(back.drivetrain.gear == c.drivetrain.gear);
    CHECK(back.drivetrain.rpm == c.drivetrain.rpm);
    CHECK(back.drivetrain.gear_copies == c.drivetrain.gear_copies);
    CHECK(!back.drivetrain.clutch.has_value());
    CHECK_EQ(back.game.vehicle_resolver_rva, 0x1234u);
    CHECK_EQ(back.natives.set_engine_on, 0x3465D18749B305EBull);
    CHECK_EQ(back.natives.ped_in_vehicle_seat, 0x8F49AC9944BF22DDull);
    CHECK_EQ(back.natives.last_ped_in_vehicle_seat, 0x011502588BA7C4E6ull);
    CHECK_EQ(back.natives.seat_ped_is_using, 0xDDD5FF1AB18934A8ull);
    CHECK_EQ(back.natives.estimated_max_speed, 0x6EAD60F401AD0CBBull);
    CHECK_EQ(back.natives.vehicle_class, 0xB9A1D69F41F0839Eull);
    CHECK_EQ(back.natives.indicator_on, 0x72108D977846C5D0ull);
    CHECK_EQ(back.natives.exiting, 0x9FEA8FB799F9C643ull);
    CHECK_EQ(back.natives.interior, 0xA89B909E4BE89767ull);
    CHECK_EQ(back.natives.gameplay_cam, 0xB7CB1BED799F158Eull);
    CHECK_EQ(back.natives.cinematic_cam, 0xCE552407408387F8ull);
    CHECK_EQ(back.natives.frame_time, 0xEB31C3C7A18DFDD6ull);
    CHECK_EQ(back.natives.script_time_scale, 0xAC6FA54338A21472ull);
    CHECK_EQ(back.natives.control_pressed, 0x6A8DA5B50C5DE432ull);
    CHECK_EQ(back.natives.needs_keys, 0x4ED3FB8C7EAA94AFull);
    CHECK_EQ(back.natives.engine_running, 0xD33613CFE552CF8Aull);
    CHECK(back.bindings.clutch == c.bindings.clutch);
    CHECK(back.enabled);
    CHECK(back.developer_tools);
    CHECK(back.hud.mph);
    CHECK(back.hud.look == GaugeLook::Classic);
    CHECK(parse_config("[hud]\nstyle = Race\n").hud.look == GaugeLook::Race);
    CHECK(parse_config("[hud]\nstyle = neon\n").hud.look == GaugeLook::Auto);
    CHECK(back.bindings.open_menu == c.bindings.open_menu);
    CHECK(back.bindings.handbrake == c.bindings.handbrake);
    CHECK(keys::format_list(parse_config("[controls]\nlayout = 5\n").bindings.handbrake) == "SPACE, PAD_A"); // files from before it
    CHECK(back.bindings.open_menu_pad == c.bindings.open_menu_pad);
    CHECK(back.bindings.open_dev_pad == c.bindings.open_dev_pad);
    CHECK(back.bindings.game_buttons == c.bindings.game_buttons);
}

TEST(a_first_start_is_manual_with_the_lesson) {
    CHECK(default_config().enabled && default_config().lesson);
    const auto fresh = parse_config(serialize_config(default_config()));
    CHECK(fresh.enabled && fresh.lesson);
    const auto used = parse_config("[general]\nenabled = false\nmenu_hint_shown = true\n"); // from before the lesson
    CHECK(!used.enabled && !used.lesson);
    CHECK(parse_config("[general]\nmenu_hint_shown = false\n").lesson);
    CHECK(parse_config("[general]\nmenu_hint_shown = true\nlesson = true\n").lesson);
    Config over = default_config();
    over.lesson = false;
    CHECK(!parse_config(serialize_config(over)).lesson);
}

TEST(the_menu_and_developer_combos_changed_places) {
    const auto now = default_config().bindings;
    CHECK(keys::format_list(now.open_menu_pad) == "PAD_BACK, PAD_Y");
    const auto moved = parse_config("[controls]\nlayout = 4\nopen_menu_pad = PAD_BACK, PAD_START\nopen_dev_pad = PAD_BACK, PAD_Y\n").bindings;
    CHECK(moved.open_menu_pad == now.open_menu_pad && moved.open_dev_pad == now.open_dev_pad);
    const auto own = parse_config("[controls]\nlayout = 4\nopen_menu_pad = PAD_LS, PAD_RS\nopen_dev_pad = PAD_BACK, PAD_Y\n").bindings;
    CHECK(keys::format_list(own.open_menu_pad) == "PAD_LS, PAD_RS" && keys::format_list(own.open_dev_pad) == "PAD_BACK, PAD_Y");
    const auto chosen = parse_config("[controls]\nlayout = 5\nopen_menu_pad = PAD_BACK, PAD_START\nopen_dev_pad = PAD_BACK, PAD_Y\n").bindings;
    CHECK(keys::format_list(chosen.open_menu_pad) == "PAD_BACK, PAD_START");
}

TEST(settings_from_before_the_menu_are_moved_over) {
    const auto old = parse_config("[general]\nenabled_on_start = true\n[controls]\ntoggle_mod = F9\ntoggle_panel = F8\n"
                                  "[drivetrain]\ngear = \n", nullptr);
    CHECK(old.enabled);
    CHECK(old.bindings.toggle_mod.empty());
    CHECK(old.bindings.toggle_panel.empty());
    CHECK(!old.bindings.open_menu.empty());
    CHECK(old.drivetrain.gear.has_value()); // never mapped: the known field for this build
    const auto own = parse_config("[controls]\ntoggle_mod = F2\n", nullptr);
    CHECK_EQ(own.bindings.toggle_mod.size(), 1u);
    CHECK_EQ(own.bindings.open_dev_pad.size(), 2u); // files from before it get the default
    const auto chosen = parse_config("[controls]\ntoggle_mod = F9\nopen_menu = F4\n", nullptr);
    CHECK_EQ(chosen.bindings.toggle_mod.size(), 1u); // set after the move: the player's own choice
}

TEST(untouched_old_keys_become_the_new_ones) {
    const std::string old = "[controls]\nshift_up = LSHIFT, PAD_B\nshift_down = LCTRL, PAD_X\nneutral = N\n"
                            "clutch = Z, PAD_LB\nengine_start = X, PAD_RIGHT\ngear_1 = \n";
    const auto moved = parse_config(old).bindings;
    const auto now = default_config().bindings;
    CHECK(moved.clutch == now.clutch && moved.shift_up == now.shift_up && moved.shift_down == now.shift_down);
    CHECK(moved.neutral == now.neutral && moved.engine_start == now.engine_start);
    CHECK(parse_config("").bindings.clutch == now.clutch);

    const auto own = parse_config(old + "gear_2 = 2\n").bindings; // changed by the player: all of it stays
    CHECK(keys::format_list(own.clutch) == "Z, PAD_LB");
    const auto part = parse_config("[controls]\nshift_up = E\n").bindings;
    CHECK(keys::format_list(part.shift_up) == "E");
    CHECK(keys::format_list(part.shift_down) == "LCTRL, PAD_X"); // nothing twice

    const std::string second = "[controls]\nlayout = 2\nshift_up = E, PAD_B\nshift_down = Q, PAD_X\n";
    CHECK(keys::format_list(parse_config(second).bindings.shift_up) == "E, WHEEL_UP, PAD_B");
    CHECK(keys::format_list(parse_config(second + "neutral = G\n").bindings.shift_up) == "E, PAD_B");

    auto again = parse_config(old); // back to the old keys, by choice
    again.bindings = own;
    again.bindings.gears = {};
    CHECK(keys::format_list(parse_config(serialize_config(again)).bindings.clutch) == "Z, PAD_LB");
}

TEST(combos_that_opened_the_phone_are_replaced) {
    const std::string third = "[controls]\nlayout = 3\nshift_up = E, PAD_B\nopen_menu = F4\nopen_menu_pad = PAD_RB, PAD_DOWN\n";
    const auto now = default_config().bindings;
    const auto moved = parse_config(third + "open_dev_pad = PAD_RB, PAD_UP\n").bindings;
    CHECK(moved.open_menu_pad == now.open_menu_pad && moved.open_dev_pad == now.open_dev_pad);
    CHECK(moved.game_buttons == now.game_buttons && !now.game_buttons.empty());
    CHECK(keys::format_list(moved.shift_up) == "E, PAD_B");  // its driving keys are not old ones
    CHECK(moved.shift_down == now.shift_down);
    const auto own = parse_config(third + "open_dev_pad = PAD_LS, PAD_RS\n").bindings;
    CHECK(keys::format_list(own.open_dev_pad) == "PAD_LS, PAD_RS");
    CHECK(keys::format_list(parse_config("[controls]\nlayout = 4\nopen_menu_pad = PAD_RB, PAD_DOWN\n").bindings.open_menu_pad) ==
        "PAD_RB, PAD_DOWN"); // by choice
    CHECK(parse_config("[controls]\nlayout = 4\ngame_buttons = \n").bindings.game_buttons.empty());
}

TEST(a_cleared_field_stays_cleared) {
    Config c = default_config();
    c.drivetrain.gear.reset();
    CHECK(!parse_config(serialize_config(c), nullptr).drivetrain.gear.has_value());
}

TEST(what_depends_on_the_game_build_is_only_saved_when_changed) {
    const auto text = serialize_config(default_config());
    for (const char* key : {"gear", "rpm", "gear_copies", "image_timestamp", "component_count_rva", "player_ped", "phone_state"}) {
        CHECK(text.find(std::string("\n; ") + key + " = ") != std::string::npos);
        CHECK(text.find(std::string("\n") + key + " = ") == std::string::npos);
    }
    CHECK(text.find("\nflywheel = ") != std::string::npos); // the player's settings are all there
    CHECK(text.find("\nlayout = ") != std::string::npos);

    Config c = default_config();
    c.game.image_size = 0x1000;
    c.drivetrain.gear.reset();
    const auto changed = serialize_config(c);
    CHECK(changed.find("\nimage_size = 0x1000\n") != std::string::npos);
    CHECK(changed.find("\ngear = none\n") != std::string::npos);
    CHECK(changed.find("\n; image_timestamp = ") != std::string::npos);
    CHECK_EQ(parse_config(changed).game.image_size, 0x1000u);
}

TEST(numbers_that_are_none_keep_the_default) {
    for (const char* bad : {"nan", "inf", "-inf", "1e99", "0,5", "", "1x"})
        CHECK_NEAR(parse_config(std::string("[hud]\nscale = ") + bad + "\n").hud.scale, 1.0f, 1e-6f);
    CHECK_NEAR(parse_config("[hud]\nscale = +1.25\n").hud.scale, 1.25f, 1e-6f);
    CHECK_NEAR(parse_config("[hud]\nscale = .5\n").hud.scale, 0.5f, 1e-6f);
}

TEST(config_reports_bad_entries_and_keeps_defaults) {
    std::vector<std::string> warnings;
    const Config c = parse_config("[controls]\nshift_up = NOPE\n[drivetrain]\ngear = garbage\n", &warnings);
    CHECK_EQ(warnings.size(), 2u);
    CHECK(c.bindings.shift_up.empty());
    CHECK(!c.drivetrain.gear.has_value());
    CHECK_EQ(c.gearbox.top_gear, 6);
}

TEST(engine_settings_round_trip) {
    Config c = default_config();
    c.hold_gear = false;
    c.burnout = false;
    c.slip_clutch = false;
    c.clutch_bite = 0.25f;
    c.clutch_sync_time = 0.4f;
    c.coast_sound = 0.7f;
    c.engine_braking = 1.6f;
    c.flywheel = 3.5f;
    c.downshift_time = 0.55f;
    c.drift_momentum = 0.8f;
    c.hud.shift_notice = false;
    CHECK(!c.hud.inputs);
    c.hud.inputs = true;
    c.clutch_button_time = 0.2f;
    c.rev_rise_time = 0.45f;
    c.rev_fall_time = 1.7f;
    const auto parsed = parse_config(serialize_config(c), nullptr);
    CHECK(parsed.direct_clutch);
    CHECK(!parsed.hold_gear);
    CHECK(!parsed.burnout);
    CHECK(parsed.rollback);
    CHECK(!parsed.slip_clutch);
    CHECK_NEAR(parsed.clutch_bite, 0.25f, 1e-6f);
    CHECK_NEAR(parsed.clutch_sync_time, 0.4f, 1e-6f);
    CHECK_NEAR(parsed.coast_sound, 0.7f, 1e-6f);
    CHECK_NEAR(parsed.engine_braking, 1.6f, 1e-6f);
    CHECK_NEAR(parsed.flywheel, 3.5f, 1e-6f);
    CHECK_NEAR(parsed.downshift_time, 0.55f, 1e-6f);
    CHECK_NEAR(parsed.drift_momentum, 0.8f, 1e-6f);
    CHECK(!parsed.hud.shift_notice);
    CHECK(parsed.hud.inputs);
    CHECK_NEAR(parsed.clutch_button_time, 0.2f, 1e-6f);
    CHECK_NEAR(parsed.rev_rise_time, 0.45f, 1e-6f);
    CHECK_NEAR(parsed.rev_fall_time, 1.7f, 1e-6f);
    CHECK(parse_config("", nullptr).slip_clutch);
    CHECK(parsed.key_throttle_ramp);
    CHECK(parse_config("", nullptr).hold_gear); // older settings files get the defaults
}

TEST(launch_settings_round_trip) {
    Config c = default_config();
    c.engine_inertia = 0.4f;
    c.stall_lurch = 3.5f;
    c.launch_assist = false;
    const auto back = parse_config(serialize_config(c), nullptr);
    CHECK_NEAR(back.engine_inertia, 0.4f, 1e-6f);
    CHECK_NEAR(back.stall_lurch, 3.5f, 1e-6f);
    CHECK(!back.launch_assist);
    CHECK_NEAR(back.gearbox.launch_throttle, c.gearbox.launch_throttle, 1e-6f); // has a comment behind it
    CHECK_NEAR(back.gearbox.stall_rpm, c.gearbox.stall_rpm, 1e-6f);
}

TEST(old_reverse_limit_is_replaced_but_custom_ones_kept) {
    for (const char* text : {"[gearbox]\nreverse_max_speed = 2\n", "[gearbox]\nreverse_max_speed = 4.5\n"})
        CHECK_NEAR(parse_config(text, nullptr).gearbox.reverse_max_speed, 11.0f, 1e-6f);
    CHECK_NEAR(parse_config("[gearbox]\nreverse_max_speed = 3\n", nullptr).gearbox.reverse_max_speed, 3.0f, 1e-6f);
}

TEST(old_stall_defaults_are_replaced_but_custom_ones_kept) {
    for (const char* text : {"[gearbox]\nstall_rpm = 0.12\nstall_time = 0.35\nlaunch_throttle = 0.45\n",
                             "[gearbox]\nstall_rpm = 0.06\nstall_time = 0.8\nlaunch_throttle = 0.15\n",
                             "[gearbox]\nstall_rpm = 0.12\nstall_time = 0.4\nlaunch_throttle = 0.15\n"}) {
        const auto old = parse_config(text, nullptr);
        CHECK_NEAR(old.gearbox.stall_rpm, 0.12f, 1e-6f);
        CHECK_NEAR(old.gearbox.stall_time, 0.4f, 1e-6f);
        CHECK_NEAR(old.gearbox.launch_throttle, 0.06f, 1e-6f);
    }
    const auto own = parse_config("[gearbox]\nstall_rpm = 0.12\nstall_time = 0.5\nlaunch_throttle = 0.45\n", nullptr);
    CHECK_NEAR(own.gearbox.stall_rpm, 0.12f, 1e-6f);
    CHECK_NEAR(own.gearbox.stall_time, 0.5f, 1e-6f);
}

TEST(the_old_seat_native_is_replaced_but_a_chosen_one_is_kept) {
    const auto old = parse_config("[natives]\nped_in_vehicle_seat = 0x11502588BA7C4E6\n"); // as it was saved
    CHECK_EQ(old.natives.ped_in_vehicle_seat, 0x8F49AC9944BF22DDull);
    CHECK_EQ(old.natives.last_ped_in_vehicle_seat, 0x011502588BA7C4E6ull);
    CHECK_EQ(parse_config("[natives]\nped_in_vehicle_seat = 0x1234\n").natives.ped_in_vehicle_seat, 0x1234ull);
}

TEST(old_default_rev_times_are_replaced_but_chosen_ones_are_kept) {
    const auto old = parse_config("[engine]\nrev_rise_time = 0.3\nrev_fall_time = 1.2\n");
    CHECK_NEAR(old.rev_rise_time, Config{}.rev_rise_time, 1e-6f);
    CHECK_NEAR(old.rev_fall_time, Config{}.rev_fall_time, 1e-6f);
    const auto chosen = parse_config("[engine]\nrev_rise_time = 0.3\nrev_fall_time = 1.0\n");
    CHECK_NEAR(chosen.rev_rise_time, 0.3f, 1e-6f);
    CHECK_NEAR(chosen.rev_fall_time, 1.0f, 1e-6f);
}

TEST(clutchless_setting_round_trips) {
    auto config = default_config();
    config.gearbox.clutchless_shifts = !config.gearbox.clutchless_shifts;
    config.per_car_engine = config.real_gears = false;
    config.gearbox.lever_grind = true;
    const auto saved = parse_config(serialize_config(config));
    CHECK_EQ(saved.gearbox.clutchless_shifts, config.gearbox.clutchless_shifts);
    CHECK(!saved.per_car_engine);
    CHECK(!saved.real_gears);
    CHECK(saved.gearbox.lever_grind);
    CHECK(!feel_of(saved, true).lever_grind); // the keyboard's own
}

TEST(rumble_setting_round_trips) {
    auto config = default_config();
    config.rumble = 0.3f;
    config.trigger_effects = 0.4f;
    config.trigger_tyres = 0.7f;
    CHECK_NEAR(parse_config(serialize_config(config)).rumble, 0.3f, 1e-5f);
    CHECK_NEAR(parse_config(serialize_config(config)).trigger_effects, 0.4f, 1e-5f);
    CHECK_NEAR(parse_config("[general]\nrumble = 0.3\n").trigger_effects, 1.0f, 1e-5f); // older files
    CHECK_NEAR(parse_config(serialize_config(config)).trigger_tyres, 0.7f, 1e-5f);
    CHECK_NEAR(parse_config("[general]\ntrigger_effects = 1\n").trigger_tyres, 0.0f, 1e-5f);
}

TEST(old_presets_become_the_new_ones_for_each_device_and_chosen_settings_stay) {
    const char* hardcore = "clutch_sync_time = 0.1\nflywheel = 3.5\ndownshift_time = 0.55\nengine_inertia = 0.2\nstall_lurch = 3.5\nlaunch_assist = false\n";
    const char* easy = "clutch_sync_time = 0.2\nflywheel = 1\ndownshift_time = 0.15\nengine_inertia = 0.4\nstall_lurch = 1.5\nlaunch_assist = true\nclutchless_shifts = false\n";
    const auto c = parse_config(std::string("[gearbox]\nclutchless_shifts = true\n[engine]\n") + hardcore + "[keyboard]\nclutch_button_time = 0.15\n" + easy);
    CHECK(feel_presets()[1].matches(feel_of(c, false)));
    CHECK(feel_presets()[0].matches(feel_of(c, true)));
    CHECK_NEAR(feel_of(c, true).clutch_button_time, 0.15f, 1e-6f); // no part of a preset
    CHECK_NEAR(feel_of(c, false).engine_inertia, feel_of(c, true).engine_inertia, 1e-6f);
    CHECK(feel_presets()[1].matches(feel_of(parse_config(serialize_config(c)), false)));

    // Hardcore as it was before the lever took time: it gets that too, unless the player has turned it off.
    const std::string last = "clutchless_shifts = true\n[engine]\nclutch_sync_time = 0.1\nflywheel = 3.5\ndownshift_time = 0.55\nengine_inertia = 0.3\nstall_lurch = 2\nlaunch_assist = false\n";
    CHECK(feel_presets()[1].matches(feel_of(parse_config("[gearbox]\n" + last), false)));
    CHECK(!feel_of(parse_config("[gearbox]\nlever_grind = false\n" + last), false).lever_grind);

    const auto own = parse_config(std::string("[gearbox]\nclutchless_shifts = false\n[engine]\n") + hardcore); // changed by the player
    CHECK_NEAR(own.engine_inertia, 0.2f, 1e-6f);
    CHECK_NEAR(own.stall_lurch, 3.5f, 1e-6f);
}

TEST(the_place_of_the_games_menus_is_kept) {
    for (const auto menus : {GameMenus::Auto, GameMenus::Edge, GameMenus::Centred}) {
        Config c = default_config();
        c.hud.game_menus = menus;
        CHECK(parse_config(serialize_config(c)).hud.game_menus == menus);
    }
    CHECK(parse_config("[hud]\ngame_menus = somewhere\n").hud.game_menus == GameMenus::Auto);
}

TEST(straight_to_first_is_kept_for_each_device_and_old_hardcore_files_have_it_off) {
    Config c = default_config();
    CHECK(c.gearbox.straight_to_first);
    c.gearbox.straight_to_first = c.gearbox.ignore_extra_tap = false;
    const auto saved = parse_config(serialize_config(c));
    CHECK(!saved.gearbox.straight_to_first && !saved.gearbox.ignore_extra_tap);
    CHECK(feel_of(saved, true).ignore_extra_tap);
    CHECK(feel_of(saved, true).straight_to_first); // the keyboard's own

    const std::string rest = "lever_grind = true\nclutchless_shifts = true\n[engine]\nclutch_sync_time = 0.1\nflywheel = 3.5\ndownshift_time = 0.55\nengine_inertia = 0.3\nstall_lurch = 2\nlaunch_assist = false\n";
    CHECK(feel_presets()[1].matches(feel_of(parse_config("[gearbox]\n" + rest), false)));
    CHECK(feel_of(parse_config("[gearbox]\nstraight_to_first = true\n" + rest), false).straight_to_first);
    CHECK(parse_config("[gearbox]\nstalling = false\n").gearbox.straight_to_first);
}

TEST(reverse_to_first_and_start_with_gas_are_kept_for_each_device) {
    Config c = default_config();
    CHECK(!c.gearbox.reverse_to_first && c.gearbox.start_with_gas);
    c.gearbox.reverse_to_first = true;
    c.gearbox.start_with_gas = false;
    const auto saved = parse_config(serialize_config(c));
    CHECK(saved.gearbox.reverse_to_first && !saved.gearbox.start_with_gas);
    CHECK(!feel_of(saved, true).reverse_to_first && feel_of(saved, true).start_with_gas); // the keyboard's own
    CHECK(feel_presets()[0].matches(feel_of(saved, false))); // no part of a preset
}
