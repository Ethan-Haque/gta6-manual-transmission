#include "config.hpp"

#include "core/ini.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace {

std::string hex(std::uint64_t value) {
    char text[24];
    std::snprintf(text, sizeof(text), "0x%llX", static_cast<unsigned long long>(value));
    return text;
}

std::string number(float value) {
    char text[32]; // not printf: its decimal point is the host program's
    const auto end = std::to_chars(text, text + sizeof(text), value, std::chars_format::general, 6).ptr;
    return {text, end};
}

void read_bindings(const ini::Document& doc, const char* key, std::vector<keys::Binding>& out,
                   std::vector<std::string>* warnings) {
    const auto value = doc.get("controls", key);
    if (!value) return;
    std::vector<std::string> unknown;
    out = keys::parse_list(*value, &unknown);
    if (warnings) for (const auto& name : unknown) warnings->push_back(std::string("Unknown key '") + name + "' in controls." + key);
}

std::string gear_key(std::size_t gear) { return gear == 0 ? "gear_reverse" : "gear_" + std::to_string(gear); }

void read_field(const ini::Document& doc, const char* key, std::optional<FieldSpec>& out,
                std::vector<std::string>* warnings) {
    const auto value = doc.get("drivetrain", key);
    if (!value) return;
    if (ini::trim(*value).empty()) return; // the default
    if (ini::lower(ini::trim(*value)) == "none") { out.reset(); return; }
    out = parse_field_spec(*value);
    if (!out && warnings) warnings->push_back(std::string("Invalid drivetrain.") + key + " '" + *value + "'.");
}

void read_u32(const ini::Document& doc, const char* section, const char* key, std::uint32_t& out) {
    if (const auto value = doc.get(section, key)) {
        if (const auto parsed = ini::parse_integer(*value); parsed && *parsed >= 0 && *parsed <= 0xFFFFFFFFll)
            out = static_cast<std::uint32_t>(*parsed);
    }
}

void read_u64(const ini::Document& doc, const char* section, const char* key, std::uint64_t& out) {
    if (const auto value = doc.get(section, key)) {
        if (const auto parsed = ini::parse_integer(*value)) out = static_cast<std::uint64_t>(*parsed);
    }
}

std::string field(const std::optional<FieldSpec>& spec) {
    return spec ? format_field_spec(*spec) : std::string("none");
}

// The driving keys of older versions. The runners used most of the first for the game too.
void set_old_layout(Bindings& b, int layout) {
    if (layout >= 2) {
        b.shift_up = keys::parse_list("E, PAD_B");
        b.shift_down = keys::parse_list("Q, PAD_X");
        b.neutral = keys::parse_list("Z");
        b.clutch = keys::parse_list("LSHIFT, PAD_LB");
        b.engine_start = keys::parse_list("X, PAD_RIGHT");
        return;
    }
    b.shift_up = keys::parse_list("LSHIFT, PAD_B");
    b.shift_down = keys::parse_list("LCTRL, PAD_X");
    b.neutral = keys::parse_list("N");
    b.clutch = keys::parse_list("Z, PAD_LB");
    b.engine_start = keys::parse_list("X, PAD_RIGHT");
}

bool has_old_layout(const Bindings& b, int layout) {
    Bindings first;
    set_old_layout(first, layout);
    return b.shift_up == first.shift_up && b.shift_down == first.shift_down && b.neutral == first.neutral &&
        b.clutch == first.clutch && b.engine_start == first.engine_start && b.gears == first.gears;
}

constexpr int kLayout = 5, kDrivingLayout = 3; // the driving keys are those of 3

bool g_native_keyboard{};

} // namespace

const char* drive_cut_name(DriveCut mode) {
    switch (mode) {
    case DriveCut::Auto: return "auto";
    case DriveCut::Physics: return "physics";
    case DriveCut::Input: return "input";
    case DriveCut::Clutch: return "clutch";
    case DriveCut::Throttle: return "throttle";
    case DriveCut::Power: return "power";
    case DriveCut::None: return "none";
    }
    return "auto";
}

const char* button_names_name(ButtonNames names) {
    return names == ButtonNames::Xbox ? "xbox" : names == ButtonNames::PlayStation ? "playstation" : "auto";
}

const char* game_menus_name(GameMenus menus) {
    return menus == GameMenus::Edge ? "edge" : menus == GameMenus::Centred ? "centred" : "auto";
}

const char* gauge_look_name(GaugeLook look) {
    switch (look) {
    case GaugeLook::Modern: return "modern";
    case GaugeLook::Sport: return "sport";
    case GaugeLook::Muscle: return "muscle";
    case GaugeLook::Classic: return "classic";
    case GaugeLook::Eighties: return "80s";
    case GaugeLook::Nineties: return "90s";
    case GaugeLook::Offroad: return "offroad";
    case GaugeLook::Truck: return "truck";
    case GaugeLook::Bike: return "bike";
    case GaugeLook::Race: return "race";
    case GaugeLook::Minimal: return "minimal";
    case GaugeLook::Auto: break;
    }
    return "auto";
}

std::vector<FieldSpec> parse_field_list(std::string_view text, std::vector<std::string>* warnings) {
    std::vector<FieldSpec> specs;
    while (!text.empty()) {
        const auto comma = text.find(',');
        const auto item = ini::trim(text.substr(0, comma));
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        if (item.empty()) continue;
        if (const auto spec = parse_field_spec(item)) specs.push_back(*spec);
        else if (warnings) warnings->push_back("Invalid field '" + std::string(item) + "' in drivetrain.gear_copies.");
    }
    return specs;
}

std::string format_field_list(const std::vector<FieldSpec>& specs) {
    std::string out;
    for (const auto& spec : specs) {
        if (!out.empty()) out += ", ";
        out += format_field_spec(spec);
    }
    return out;
}

namespace {
Feel active_feel(const Config& c) {
    const auto& g = c.gearbox;
    return {g.auto_clutch, g.stalling, g.clutchless_shifts, c.launch_assist,
        g.lever_grind, g.straight_to_first, g.ignore_extra_tap, g.reverse_to_first, g.start_with_gas, c.clutch_button_time, c.clutch_sync_time, c.stall_lurch, c.engine_inertia, c.flywheel, c.downshift_time};
}
} // namespace

Feel feel_of(const Config& c, bool keyboard) { return keyboard == c.keyboard_active ? active_feel(c) : c.other_feel; }

void set_feel(Config& c, bool keyboard, const Feel& f) {
    if (keyboard != c.keyboard_active) {
        c.other_feel = f;
        return;
    }
    c.gearbox.auto_clutch = f.auto_clutch;
    c.gearbox.stalling = f.stalling;
    c.gearbox.clutchless_shifts = f.clutchless_shifts;
    c.launch_assist = f.launch_assist;
    c.gearbox.lever_grind = f.lever_grind;
    c.gearbox.straight_to_first = f.straight_to_first;
    c.gearbox.ignore_extra_tap = f.ignore_extra_tap;
    c.gearbox.reverse_to_first = f.reverse_to_first;
    c.gearbox.start_with_gas = f.start_with_gas;
    c.clutch_button_time = f.clutch_button_time;
    c.clutch_sync_time = f.clutch_sync_time;
    c.stall_lurch = f.stall_lurch;
    c.engine_inertia = f.engine_inertia;
    c.flywheel = f.flywheel;
    c.downshift_time = f.downshift_time;
}

bool FeelPreset::matches(const Feel& f) const {
    const auto same = [](float a, float b) { return std::fabs(a - b) < 0.001f; };
    return same(f.clutch_sync_time, clutch_sync_time) && same(f.stall_lurch, stall_lurch) && same(f.engine_inertia, engine_inertia) &&
        same(f.flywheel, flywheel) && same(f.downshift_time, downshift_time) && f.launch_assist == launch_assist &&
        f.clutchless_shifts == clutchless_shifts && f.lever_grind == lever_grind &&
        f.straight_to_first == straight_to_first;
}

void FeelPreset::apply(Feel& f) const {
    f.clutch_sync_time = clutch_sync_time;
    f.stall_lurch = stall_lurch;
    f.engine_inertia = engine_inertia;
    f.flywheel = flywheel;
    f.downshift_time = downshift_time;
    f.launch_assist = launch_assist;
    f.clutchless_shifts = clutchless_shifts;
    f.lever_grind = lever_grind;
    f.straight_to_first = straight_to_first;
}

const std::array<FeelPreset, 2>& feel_presets() {
    static const Config d;
    static const std::array<FeelPreset, 2> list{{
        {"Easy", d.clutch_sync_time, d.stall_lurch, d.engine_inertia, d.flywheel, d.downshift_time, d.launch_assist, d.gearbox.clutchless_shifts, d.gearbox.lever_grind,
            d.gearbox.straight_to_first},
        {"Hardcore", 0.1f, d.stall_lurch, d.engine_inertia, 3.5f, 0.55f, false, true, true, false}}};
    return list;
}

namespace {
// What the presets were when the car's engine still differed between them. Whoever had one of them gets the new one.
// `lever_known`, `first_known`: the file says what a rushed shift does, and whether a shift down goes straight to first when
// slow. One from before that has a preset if everything else fits.
void renew_preset(Feel& f, bool lever_known, bool first_known) {
    const FeelPreset kOld[]{{"Easy", 0.2f, 1.5f, 0.4f, 1.0f, 0.15f, true, false, f.lever_grind, f.straight_to_first},
        {"Hardcore", 0.1f, 3.5f, 0.2f, 3.5f, 0.55f, false, true, f.lever_grind, f.straight_to_first}};
    for (std::size_t i = 0; i < 2; ++i) {
        Feel guess = f;
        if (!lever_known) guess.lever_grind = feel_presets()[i].lever_grind;
        if (!first_known) guess.straight_to_first = feel_presets()[i].straight_to_first;
        if (!kOld[i].matches(f) && !feel_presets()[i].matches(guess)) continue;
        feel_presets()[i].apply(f);
        return;
    }
}
} // namespace

void use_device(Config& c, bool keyboard) {
    if (keyboard == c.keyboard_active) return;
    const Feel now = c.other_feel;
    c.other_feel = active_feel(c);
    c.keyboard_active = keyboard;
    set_feel(c, keyboard, now);
}

void use_native_keyboard(bool on) { g_native_keyboard = on; }
bool on_pengvin() noexcept { return g_native_keyboard; }

Config default_config() {
    Config config;
    config.other_feel = active_feel(config);
    auto& b = config.bindings;
    b.shift_up = keys::parse_list("E, WHEEL_UP, PAD_B");
    b.shift_down = keys::parse_list("Q, WHEEL_DOWN, PAD_X");
    if (g_native_keyboard) { // E gets the player out of the car there, Q is the radio
        b.shift_up = keys::parse_list("WHEEL_UP, PAD_B");
        b.shift_down = keys::parse_list("WHEEL_DOWN, PAD_X");
    }
    b.neutral = keys::parse_list("Z");
    b.clutch = keys::parse_list("LSHIFT, PAD_LB");
    b.engine_start = keys::parse_list("X, PAD_RIGHT");
    b.handbrake = keys::parse_list("SPACE, PAD_A");
    b.throttle = keys::parse_list("W, PAD_RT");
    b.open_menu = keys::parse_list("F4");
    b.open_menu_pad = keys::parse_list("PAD_BACK, PAD_Y");
    b.open_dev_pad = keys::parse_list("PAD_BACK, PAD_START");
    b.game_buttons = keys::parse_list("PAD_BACK");
    return config;
}

Config parse_config(std::string_view text, std::vector<std::string>* warnings) {
    const auto doc = ini::Document::parse(text);
    Config c = default_config();

    c.enabled = doc.get_bool("general", "enabled", doc.get_bool("general", "enabled_on_start", c.enabled)); // its old name
    c.menu_hint_shown = doc.get_bool("general", "menu_hint_shown", c.menu_hint_shown);
    c.lesson = doc.get_bool("general", "lesson", !c.menu_hint_shown); // files from before it: not for players who know the mod
    c.check_updates = doc.get_bool("general", "check_updates", c.check_updates);
    if (const auto told = doc.get("general", "update_told")) c.update_told = std::string(ini::trim(*told));
    c.developer_tools = doc.get_bool("general", "developer_tools", c.developer_tools);
    c.use_controller = doc.get_bool("general", "use_controller", c.use_controller);
    if (const auto names = doc.get("general", "button_names")) {
        const auto wanted = ini::lower(ini::trim(*names));
        for (const auto n : {ButtonNames::Auto, ButtonNames::Xbox, ButtonNames::PlayStation})
            if (wanted == button_names_name(n)) c.button_names = n;
    }
    // Replaces keyboard_clutch_release_time, whose old default of 0.3 made every shift late.
    c.clutch_button_time = doc.get_float("general", "clutch_button_time", c.clutch_button_time);
    c.trigger_deadzone = doc.get_float("general", "trigger_deadzone", c.trigger_deadzone);

    c.rumble = doc.get_float("general", "rumble", c.rumble);
    c.trigger_effects = doc.get_float("general", "trigger_effects", c.trigger_effects);
    c.trigger_tyres = doc.get_float("general", "trigger_tyres", c.trigger_tyres);
    c.pengvin_stage = std::clamp(doc.get_int("pengvin", "stage", c.pengvin_stage), 1, kPengvinStages);

    const int layout = doc.get_int("controls", "layout", 1);
    if (layout < kDrivingLayout) set_old_layout(c.bindings, layout); // for what the file leaves out
    read_bindings(doc, "shift_up", c.bindings.shift_up, warnings);
    read_bindings(doc, "shift_down", c.bindings.shift_down, warnings);
    read_bindings(doc, "neutral", c.bindings.neutral, warnings);
    read_bindings(doc, "clutch", c.bindings.clutch, warnings);
    read_bindings(doc, "engine_start", c.bindings.engine_start, warnings);
    for (std::size_t i = 0; i < c.bindings.gears.size(); ++i)
        read_bindings(doc, gear_key(i).c_str(), c.bindings.gears[i], warnings);
    if (layout < kDrivingLayout && has_old_layout(c.bindings, layout)) { // never changed: the new keys
        const auto now = default_config().bindings;
        c.bindings.shift_up = now.shift_up;
        c.bindings.shift_down = now.shift_down;
        c.bindings.neutral = now.neutral;
        c.bindings.clutch = now.clutch;
        c.bindings.engine_start = now.engine_start;
    }
    read_bindings(doc, "handbrake", c.bindings.handbrake, warnings);
    read_bindings(doc, "throttle", c.bindings.throttle, warnings);
    read_bindings(doc, "toggle_mod", c.bindings.toggle_mod, warnings);
    read_bindings(doc, "toggle_panel", c.bindings.toggle_panel, warnings);
    read_bindings(doc, "open_menu", c.bindings.open_menu, warnings);
    read_bindings(doc, "open_menu_pad", c.bindings.open_menu_pad, warnings);
    read_bindings(doc, "open_dev_pad", c.bindings.open_dev_pad, warnings);
    read_bindings(doc, "game_buttons", c.bindings.game_buttons, warnings);
    if (layout < 4) { // the old combos opened the phone as well
        const auto now = default_config().bindings;
        if (c.bindings.open_menu_pad == keys::parse_list("PAD_RB, PAD_DOWN")) c.bindings.open_menu_pad = now.open_menu_pad;
        if (c.bindings.open_dev_pad == keys::parse_list("PAD_RB, PAD_UP")) c.bindings.open_dev_pad = now.open_dev_pad;
    }
    if (layout < 5) { // the two have changed places
        const auto now = default_config().bindings;
        auto& b = c.bindings;
        if (b.open_menu_pad == keys::parse_list("PAD_BACK, PAD_START")) b.open_menu_pad = now.open_menu_pad;
        if (b.open_menu_pad == now.open_menu_pad && b.open_dev_pad == keys::parse_list("PAD_BACK, PAD_Y")) b.open_dev_pad = now.open_dev_pad;
    }
    // Files from before the in-game menu hold the old default keys, which VODKA used itself.
    if (!doc.get("controls", "open_menu")) {
        if (c.bindings.toggle_mod == keys::parse_list("F9")) c.bindings.toggle_mod.clear();
        if (c.bindings.toggle_panel == keys::parse_list("F8")) c.bindings.toggle_panel.clear();
    }

    auto& g = c.gearbox;
    g.top_gear = doc.get_int("gearbox", "default_top_gear", g.top_gear);
    g.auto_clutch = doc.get_bool("gearbox", "auto_clutch", g.auto_clutch);
    g.stalling = doc.get_bool("gearbox", "stalling", g.stalling);
    g.clutchless_shifts = doc.get_bool("gearbox", "clutchless_shifts", g.clutchless_shifts);
    g.lever_grind = doc.get_bool("gearbox", "lever_grind", g.lever_grind);
    g.straight_to_first = doc.get_bool("gearbox", "straight_to_first", g.straight_to_first);
    g.ignore_extra_tap = doc.get_bool("gearbox", "ignore_extra_tap", g.ignore_extra_tap);
    g.reverse_to_first = doc.get_bool("gearbox", "reverse_to_first", g.reverse_to_first);
    g.start_with_gas = doc.get_bool("gearbox", "start_with_gas", g.start_with_gas);
    g.clutch_shift_threshold = doc.get_float("gearbox", "clutch_shift_threshold", g.clutch_shift_threshold);
    g.stall_engagement = doc.get_float("gearbox", "stall_engagement", g.stall_engagement);
    g.stall_rpm = doc.get_float("gearbox", "stall_rpm", g.stall_rpm);
    g.stall_time = doc.get_float("gearbox", "stall_time", g.stall_time);
    g.launch_throttle = doc.get_float("gearbox", "launch_throttle", g.launch_throttle);
    // Saved mt.ini files hold earlier defaults: the first needed too much throttle, the second hardly stalled,
    // the third stalled on light gas, and the fourth never did.
    const auto saved = [&g](float rpm, float time, float throttle) {
        return g.stall_rpm == rpm && g.stall_time == time && g.launch_throttle == throttle;
    };
    if (saved(0.12f, 0.35f, 0.45f) || saved(0.06f, 0.8f, 0.15f) || saved(0.12f, 0.4f, 0.15f) ||
        saved(0.12f, 0.4f, 0.04f)) {
        const trans::GearboxConfig defaults;
        g.stall_rpm = defaults.stall_rpm;
        g.stall_time = defaults.stall_time;
        g.launch_throttle = defaults.launch_throttle;
    }
    g.reverse_max_speed = doc.get_float("gearbox", "reverse_max_speed", g.reverse_max_speed);
    if (g.reverse_max_speed == 2.0f || g.reverse_max_speed == 4.5f) // the old defaults
        g.reverse_max_speed = trans::GearboxConfig{}.reverse_max_speed;
    g.top_speed = doc.get_float("gearbox", "top_speed_estimate", g.top_speed);
    g.idle_rpm = doc.get_float("gearbox", "idle_rpm", g.idle_rpm);
    g.shift_light_rpm = doc.get_float("gearbox", "shift_light_rpm", g.shift_light_rpm);
    g.auto_clutch_time = doc.get_float("gearbox", "auto_clutch_time", g.auto_clutch_time);

    auto& d = c.drivetrain;
    read_field(doc, "gear", d.gear, warnings);
    read_field(doc, "next_gear", d.next_gear, warnings);
    read_field(doc, "rpm", d.rpm, warnings);
    read_field(doc, "clutch", d.clutch, warnings);
    read_field(doc, "top_gear", d.top_gear, warnings);
    read_field(doc, "throttle", d.throttle, warnings);
    d.clutch_inverted = doc.get_bool("drivetrain", "clutch_inverted", d.clutch_inverted);
    c.direct_clutch = doc.get_bool("engine", "direct_clutch", c.direct_clutch);
    c.slip_clutch = doc.get_bool("engine", "slip_clutch", c.slip_clutch);
    c.clutch_bite = doc.get_float("engine", "clutch_bite", c.clutch_bite);
    c.clutch_sync_time = doc.get_float("engine", "clutch_sync_time", c.clutch_sync_time);
    c.flywheel = doc.get_float("engine", "flywheel", c.flywheel);
    c.downshift_time = doc.get_float("engine", "downshift_time", c.downshift_time);
    c.drift_momentum = doc.get_float("engine", "drift_momentum", c.drift_momentum);
    c.engine_inertia = doc.get_float("engine", "engine_inertia", c.engine_inertia);
    c.stall_lurch = doc.get_float("engine", "stall_lurch", c.stall_lurch);
    c.launch_assist = doc.get_bool("engine", "launch_assist", c.launch_assist);
    c.rev_rise_time = doc.get_float("engine", "rev_rise_time", c.rev_rise_time);
    c.rev_fall_time = doc.get_float("engine", "rev_fall_time", c.rev_fall_time);
    // The old defaults: any touch of the gas overshot a downshift.
    if (c.rev_rise_time == 0.3f && c.rev_fall_time == 1.2f) {
        c.rev_rise_time = Config{}.rev_rise_time;
        c.rev_fall_time = Config{}.rev_fall_time;
    }
    c.per_car_engine = doc.get_bool("engine", "per_car_engine", c.per_car_engine);
    c.real_gears = doc.get_bool("engine", "real_gears", c.real_gears);
    c.coast_sound = doc.get_float("engine", "coast_sound", c.coast_sound);
    c.engine_braking = doc.get_float("engine", "engine_braking", c.engine_braking);
    c.hold_gear = doc.get_bool("engine", "hold_gear", c.hold_gear);
    c.rollback = doc.get_bool("engine", "rollback", c.rollback);
    c.burnout = doc.get_bool("engine", "burnout", c.burnout);
    c.key_throttle_ramp = doc.get_bool("engine", "key_throttle_ramp", c.key_throttle_ramp);
    if (const auto mode = doc.get("drivetrain", "drive_cut")) {
        const auto m = ini::lower(*mode);
        bool known = false;
        for (const auto candidate : {DriveCut::Auto, DriveCut::Physics, DriveCut::Input, DriveCut::Clutch, DriveCut::Throttle, DriveCut::Power, DriveCut::None}) {
            if (m == drive_cut_name(candidate)) { d.drive_cut = candidate; known = true; }
        }
        if (!known && warnings) warnings->push_back("Unknown drivetrain.drive_cut '" + *mode + "'.");
    }
    if (const auto copies = doc.get("drivetrain", "gear_copies")) d.gear_copies = parse_field_list(*copies, warnings);
    d.reverse_gear_value = doc.get_int("drivetrain", "reverse_gear_value", d.reverse_gear_value);
    d.rpm_scale = doc.get_float("drivetrain", "rpm_scale", d.rpm_scale);

    auto& a = c.game;
    read_u32(doc, "game", "image_timestamp", a.image_timestamp);
    read_u32(doc, "game", "image_size", a.image_size);
    read_u32(doc, "game", "vehicle_resolver_rva", a.vehicle_resolver_rva);
    read_u32(doc, "game", "component_index_table_rva", a.component_index_table_rva);
    read_u32(doc, "game", "component_count_rva", a.component_count_rva);
    read_u32(doc, "game", "component_data_table_rva", a.component_data_table_rva);
    read_u32(doc, "game", "entity_handle_offset", a.entity_handle_offset);
    read_u32(doc, "game", "gameinput_getter_rva", a.gameinput_getter_rva);
    read_u32(doc, "game", "gameinput_global_rva", a.gameinput_global_rva);
    read_u32(doc, "game", "pad_effects_slot_rva", a.pad_effects_slot_rva);
    read_u32(doc, "game", "pad_effects_handler_rva", a.pad_effects_handler_rva);
    read_u32(doc, "game", "scan_entity_bytes", a.scan_entity_bytes);
    read_u32(doc, "game", "scan_component_bytes", a.scan_component_bytes);

    auto& n = c.natives;
    read_u64(doc, "natives", "player_ped", n.player_ped);
    read_u64(doc, "natives", "vehicle_ped_is_in", n.vehicle_ped_is_in);
    read_u64(doc, "natives", "ped_in_vehicle_seat", n.ped_in_vehicle_seat);
    read_u64(doc, "natives", "last_ped_in_vehicle_seat", n.last_ped_in_vehicle_seat);
    read_u64(doc, "natives", "seat_ped_is_using", n.seat_ped_is_using);
    read_u64(doc, "natives", "entity_exists", n.entity_exists);
    read_u64(doc, "natives", "entity_speed", n.entity_speed);
    read_u64(doc, "natives", "set_engine_on", n.set_engine_on);
    read_u64(doc, "natives", "power_multiplier", n.power_multiplier);
    read_u64(doc, "natives", "set_handbrake", n.set_handbrake);
    read_u64(doc, "natives", "speed_vector", n.speed_vector);
    read_u64(doc, "natives", "forward_vector", n.forward_vector);
    read_u64(doc, "natives", "set_velocity", n.set_velocity);
    read_u64(doc, "natives", "in_air", n.in_air);
    read_u64(doc, "natives", "entity_coords", n.entity_coords);
    read_u64(doc, "natives", "set_dynamic", n.set_dynamic);
    read_u64(doc, "natives", "set_burnout", n.set_burnout);
    read_u64(doc, "natives", "screen_faded_out", n.screen_faded_out);
    read_u64(doc, "natives", "player_dead", n.player_dead);
    read_u64(doc, "natives", "estimated_max_speed", n.estimated_max_speed);
    read_u64(doc, "natives", "vehicle_class", n.vehicle_class);
    read_u64(doc, "natives", "indicator_on", n.indicator_on);
    read_u64(doc, "natives", "entity_model", n.entity_model);
    read_u64(doc, "natives", "phone_active", n.phone_active);
    read_u64(doc, "natives", "phone_task", n.phone_task);
    read_u64(doc, "natives", "phone_state", n.phone_state);
    read_u64(doc, "natives", "exiting", n.exiting);
    read_u64(doc, "natives", "interior", n.interior);
    read_u64(doc, "natives", "gameplay_cam", n.gameplay_cam);
    read_u64(doc, "natives", "cinematic_cam", n.cinematic_cam);
    read_u64(doc, "natives", "frame_time", n.frame_time);
    read_u64(doc, "natives", "script_time_scale", n.script_time_scale);
    read_u64(doc, "natives", "control_pressed", n.control_pressed);
    read_u64(doc, "natives", "needs_keys", n.needs_keys);
    read_u64(doc, "natives", "engine_running", n.engine_running);
    // The old default, saved in older files: it names who left the seat last, so the victim seemed to drive a stolen car.
    if (n.ped_in_vehicle_seat == 0x011502588BA7C4E6) n.ped_in_vehicle_seat = NativeHashes{}.ped_in_vehicle_seat;

    c.hud.enabled = doc.get_bool("hud", "enabled", c.hud.enabled);
    if (const auto style = doc.get("hud", "style")) {
        const auto wanted = ini::lower(ini::trim(*style));
        for (int i = 0; i < kGaugeLooks; ++i)
            if (const auto look = static_cast<GaugeLook>(i); wanted == gauge_look_name(look)) c.hud.look = look;
    }
    c.hud.x = doc.get_float("hud", "x", c.hud.x);
    c.hud.y = doc.get_float("hud", "y", c.hud.y);
    c.hud.scale = doc.get_float("hud", "scale", c.hud.scale);
    if (const auto menus = doc.get("hud", "game_menus")) {
        const auto wanted = ini::lower(ini::trim(*menus));
        c.hud.game_menus = wanted == "edge" ? GameMenus::Edge : wanted == "centred" ? GameMenus::Centred : GameMenus::Auto;
    }
    c.hud.mph = doc.get_bool("hud", "mph", c.hud.mph);
    c.hud.shift_notice = doc.get_bool("hud", "shift_notice", c.hud.shift_notice);
    c.hud.inputs = doc.get_bool("hud", "inputs", c.hud.inputs);
    c.hud.hdr_nits = doc.get_float("hud", "hdr_nits", c.hud.hdr_nits);

    Feel k = active_feel(c); // files from before it: the same for both
    k.auto_clutch = doc.get_bool("keyboard", "auto_clutch", k.auto_clutch);
    k.stalling = doc.get_bool("keyboard", "stalling", k.stalling);
    k.clutchless_shifts = doc.get_bool("keyboard", "clutchless_shifts", k.clutchless_shifts);
    k.lever_grind = doc.get_bool("keyboard", "lever_grind", k.lever_grind);
    k.straight_to_first = doc.get_bool("keyboard", "straight_to_first", k.straight_to_first);
    k.ignore_extra_tap = doc.get_bool("keyboard", "ignore_extra_tap", k.ignore_extra_tap);
    k.reverse_to_first = doc.get_bool("keyboard", "reverse_to_first", k.reverse_to_first);
    k.start_with_gas = doc.get_bool("keyboard", "start_with_gas", k.start_with_gas);
    k.launch_assist = doc.get_bool("keyboard", "launch_assist", k.launch_assist);
    k.clutch_button_time = doc.get_float("keyboard", "clutch_button_time", k.clutch_button_time);
    k.clutch_sync_time = doc.get_float("keyboard", "clutch_sync_time", k.clutch_sync_time);
    k.stall_lurch = doc.get_float("keyboard", "stall_lurch", k.stall_lurch);
    k.engine_inertia = doc.get_float("keyboard", "engine_inertia", k.engine_inertia);
    k.flywheel = doc.get_float("keyboard", "flywheel", k.flywheel);
    k.downshift_time = doc.get_float("keyboard", "downshift_time", k.downshift_time);
    // Both only now: what the keyboard's section leaves out is the controller's as it was saved.
    renew_preset(k, doc.get("keyboard", "lever_grind").has_value(), doc.get("keyboard", "straight_to_first").has_value());
    c.other_feel = k;
    Feel own = active_feel(c);
    renew_preset(own, doc.get("gearbox", "lever_grind").has_value(), doc.get("gearbox", "straight_to_first").has_value());
    set_feel(c, false, own);
    return c;
}

namespace {

// What depends on the build of the game.
std::string game_sections(const Config& c) {
    std::ostringstream o;
    const auto& d = c.drivetrain;
    const auto& a = c.game;
    const auto& n = c.natives;
    o << "; Where the game keeps each value: e+OFFSET:TYPE (vehicle entity) or cN+OFFSET:TYPE\n"
         "; (ECS component N). Types: u8 i8 u16 i16 u32 i32 f32. none: not known. The developer pages\n"
         "; find them; see docs/mapping.md. In this section and the next two a line that starts\n"
         "; with ';' shows the default, which a new version of the mod may change: remove the ';' to set your own.\n"
         "[drivetrain]\n"
      << "gear = " << field(d.gear) << "\n"
      << "next_gear = " << field(d.next_gear) << "\n"
      << "rpm = " << field(d.rpm) << "\n"
      << "clutch = " << field(d.clutch) << "\n"
      << "top_gear = " << field(d.top_gear) << "\n"
      << "throttle = " << field(d.throttle) << "\n"
      << "clutch_inverted = " << (d.clutch_inverted ? "true" : "false") << "\n"
      << "drive_cut = " << drive_cut_name(d.drive_cut) << "   ; auto | physics | input | clutch | throttle | power | none\n"
      << "gear_copies = " << format_field_list(d.gear_copies) << "\n"
      << "reverse_gear_value = " << d.reverse_gear_value << "\n"
      << "rpm_scale = " << number(d.rpm_scale) << "\n\n";
    o << "; Build-specific addresses (defaults: Scarlett 1.0.2.1).\n"
         "[game]\n"
      << "image_timestamp = " << hex(a.image_timestamp) << "\n"
      << "image_size = " << hex(a.image_size) << "\n"
      << "vehicle_resolver_rva = " << hex(a.vehicle_resolver_rva) << "\n"
      << "component_index_table_rva = " << hex(a.component_index_table_rva) << "\n"
      << "component_count_rva = " << hex(a.component_count_rva) << "\n"
      << "component_data_table_rva = " << hex(a.component_data_table_rva) << "\n"
      << "entity_handle_offset = " << hex(a.entity_handle_offset) << "\n"
      << "gameinput_getter_rva = " << hex(a.gameinput_getter_rva) << "\n"
      << "gameinput_global_rva = " << hex(a.gameinput_global_rva) << "\n"
      << "pad_effects_slot_rva = " << hex(a.pad_effects_slot_rva) << "\n"
      << "pad_effects_handler_rva = " << hex(a.pad_effects_handler_rva) << "\n"
      << "scan_entity_bytes = " << hex(a.scan_entity_bytes) << "\n"
      << "scan_component_bytes = " << hex(a.scan_component_bytes) << "\n\n";
    o << "[natives]\n"
      << "player_ped = " << hex(n.player_ped) << "\n"
      << "vehicle_ped_is_in = " << hex(n.vehicle_ped_is_in) << "\n"
      << "ped_in_vehicle_seat = " << hex(n.ped_in_vehicle_seat) << "\n"
      << "last_ped_in_vehicle_seat = " << hex(n.last_ped_in_vehicle_seat) << "\n"
      << "seat_ped_is_using = " << hex(n.seat_ped_is_using) << "\n"
      << "entity_exists = " << hex(n.entity_exists) << "\n"
      << "entity_speed = " << hex(n.entity_speed) << "\n"
      << "set_engine_on = " << hex(n.set_engine_on) << "\n"
      << "power_multiplier = " << hex(n.power_multiplier) << "\n"
      << "set_handbrake = " << hex(n.set_handbrake) << "\n"
      << "speed_vector = " << hex(n.speed_vector) << "\n"
      << "forward_vector = " << hex(n.forward_vector) << "\n"
      << "set_velocity = " << hex(n.set_velocity) << "\n"
      << "in_air = " << hex(n.in_air) << "\n"
      << "entity_coords = " << hex(n.entity_coords) << "\n"
      << "set_dynamic = " << hex(n.set_dynamic) << "\n"
      << "set_burnout = " << hex(n.set_burnout) << "\n"
      << "screen_faded_out = " << hex(n.screen_faded_out) << "\n"
      << "player_dead = " << hex(n.player_dead) << "\n"
      << "estimated_max_speed = " << hex(n.estimated_max_speed) << "\n"
      << "vehicle_class = " << hex(n.vehicle_class) << "\n"
      << "indicator_on = " << hex(n.indicator_on) << "\n"
      << "entity_model = " << hex(n.entity_model) << "\n"
      << "phone_active = " << hex(n.phone_active) << "\n"
      << "phone_task = " << hex(n.phone_task) << "\n"
      << "phone_state = " << hex(n.phone_state) << "\n"
      << "exiting = " << hex(n.exiting) << "\n"
      << "interior = " << hex(n.interior) << "\n"
      << "gameplay_cam = " << hex(n.gameplay_cam) << "\n"
      << "cinematic_cam = " << hex(n.cinematic_cam) << "\n"
      << "frame_time = " << hex(n.frame_time) << "\n"
      << "script_time_scale = " << hex(n.script_time_scale) << "\n"
      << "control_pressed = " << hex(n.control_pressed) << "\n"
      << "needs_keys = " << hex(n.needs_keys) << "\n"
      << "engine_running = " << hex(n.engine_running) << "\n"
      << "\n";
    return o.str();
}

// The lines that are as in `defaults` become comments. Saved as values, they would outlive the build they are for, and the
// next version of the mod would look for the old game.
std::string overrides(const std::string& text, const std::string& defaults) {
    std::istringstream lines(text), standard(defaults);
    std::string out, line, usual;
    while (std::getline(lines, line)) {
        std::getline(standard, usual);
        const bool setting = !line.empty() && line.front() != ';' && line.front() != '[';
        out += (setting && line == usual ? "; " : "") + line + "\n";
    }
    return out;
}

} // namespace

std::string serialize_config(const Config& config) {
    Config c = config;
    use_device(c, false); // the ordinary sections are the controller's
    std::ostringstream o;
    const auto& b = c.bindings;
    const auto& g = c.gearbox;
    o << "; GTA 6 Manual Transmission settings. Lines starting with ';' are comments.\n"
         "; Keys: A-Z, 0-9, F1-F24, LSHIFT, RSHIFT, LCTRL, RCTRL, LALT, RALT, SPACE, ENTER, TAB,\n"
         ";       UP, DOWN, LEFT, RIGHT, NUMPAD0-9, HOME, END, INSERT, DELETE, PAGEUP, PAGEDOWN\n"
         "; Mouse: WHEEL_UP, WHEEL_DOWN, MOUSE3 (middle), MOUSE4, MOUSE5\n"
         "; Pad:  PAD_A, PAD_B, PAD_X, PAD_Y, PAD_LB, PAD_RB, PAD_LT, PAD_RT, PAD_LS, PAD_RS,\n"
         ";       PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_START, PAD_BACK\n"
         "; Several bindings per action: separate them with commas.\n\n";
    o << "[general]\n"
      << "enabled = " << (c.enabled ? "true" : "false") << " ; manual mode, set in the in-game menu\n"
      << "menu_hint_shown = " << (c.menu_hint_shown ? "true" : "false") << "\n"
      << "lesson = " << (c.lesson ? "true" : "false") << " ; tips while you drive, one step at a time; turns itself off at the end\n"
      << "check_updates = " << (c.check_updates ? "true" : "false") << " ; ask GitHub at the start of the game whether there is a new version\n"
      << "update_told = " << c.update_told << "\n"
      << "developer_tools = " << (c.developer_tools ? "true" : "false") << " ; adds the mapping and diagnostics pages to the menu\n"
      << "use_controller = " << (c.use_controller ? "true" : "false") << "\n"
      << "button_names = " << button_names_name(c.button_names) << " ; auto | xbox | playstation, what the menu and the lesson call the buttons\n"
      << "clutch_button_time = " << number(c.clutch_button_time) << " ; seconds for a released clutch key or button to come up\n"
      << "trigger_deadzone = " << number(c.trigger_deadzone) << "\n"
      << "rumble = " << number(c.rumble) << " ; 0..1, how strongly the controller tells about clutch and engine\n"
      << "trigger_effects = " << number(c.trigger_effects) << " ; 0..1, the same in a DualSense's gas trigger, only on PengVIn; 0 leaves it to the game\n"
      << "trigger_tyres = " << number(c.trigger_tyres) << " ; 0..1, how strongly it shakes when the tyres spin or the car drifts; 0: not at all\n\n";
    if (g_native_keyboard)
        o << "[pengvin]\n"
          << "stage = " << c.pengvin_stage << " ; 1 only looks, 2 drives with a controller, 3 adds gauge and menu, 4 keyboard, wheel and rumble; restart the game\n\n";
    o << "[controls]\n"
      << "layout = " << kLayout << " ; version of the default keys, leave it\n"
      << "shift_up = " << keys::format_list(b.shift_up) << "\n"
      << "shift_down = " << keys::format_list(b.shift_down) << "\n"
      << "neutral = " << keys::format_list(b.neutral) << "\n"
      << "clutch = " << keys::format_list(b.clutch) << "\n"
      << "engine_start = " << keys::format_list(b.engine_start) << "\n";
    for (std::size_t i = 0; i < b.gears.size(); ++i) o << gear_key(i) << " = " << keys::format_list(b.gears[i]) << "\n";
    o << "handbrake = " << keys::format_list(b.handbrake) << " ; held for a slide; tapped at a standstill, the brake stays on\n";
    o << "throttle = " << keys::format_list(b.throttle) << "\n"
      << "toggle_mod = " << keys::format_list(b.toggle_mod) << "\n"
      << "toggle_panel = " << keys::format_list(b.toggle_panel) << "\n"
      << "open_menu = " << keys::format_list(b.open_menu) << "\n"
      << "open_menu_pad = " << keys::format_list(b.open_menu_pad) << " ; held together\n"
      << "open_dev_pad = " << keys::format_list(b.open_dev_pad) << " ; held together, with developer_tools only\n"
      << "game_buttons = " << keys::format_list(b.game_buttons) << " ; in a car, the other buttons are the game's while this is held\n\n";
    o << "[gearbox]\n"
      << "default_top_gear = " << g.top_gear << "      ; used until drivetrain.top_gear is known\n"
      << "auto_clutch = " << (g.auto_clutch ? "true" : "false") << "       ; a sequential box: no clutch, no stalling\n"
      << "stalling = " << (g.stalling ? "true" : "false") << "\n"
      << "clutchless_shifts = " << (g.clutchless_shifts ? "true" : "false") << "  ; off the gas, a gear goes in without the clutch once the revs match it\n"
      << "lever_grind = " << (g.lever_grind ? "true" : "false") << "       ; let the clutch out before the lever is home and the gear waits for matching revs\n"
      << "straight_to_first = " << (g.straight_to_first ? "true" : "false") << "  ; nearly standing, a shift down with the clutch in goes straight to 1st gear\n"
      << "ignore_extra_tap = " << (g.ignore_extra_tap ? "true" : "false") << "   ; and one more quick tap down after that does nothing\n"
      << "reverse_to_first = " << (g.reverse_to_first ? "true" : "false") << "  ; a shift up from reverse with the clutch in goes straight to 1st gear\n"
      << "start_with_gas = " << (g.start_with_gas ? "true" : "false") << "     ; with the clutch in or in neutral, gas starts a stalled engine\n"
      << "clutch_shift_threshold = " << number(g.clutch_shift_threshold) << "\n"
      << "stall_engagement = " << number(g.stall_engagement) << "\n"
      << "stall_rpm = " << number(g.stall_rpm) << "      ; stall_rpm and stall_time: only without the clutch hook or slip_clutch"
      << "\n"
      << "stall_time = " << number(g.stall_time) << "\n"
      << "launch_throttle = " << number(g.launch_throttle) << " ; up to this much gas pulling away can stall; full help from twice this\n"
      << "reverse_max_speed = " << number(g.reverse_max_speed) << "  ; m/s forwards, reverse goes in below this\n"
      << "top_speed_estimate = " << number(g.top_speed) << " ; m/s\n"
      << "idle_rpm = " << number(g.idle_rpm) << "\n"
      << "shift_light_rpm = " << number(g.shift_light_rpm) << "\n"
      << "auto_clutch_time = " << number(g.auto_clutch_time) << "\n\n";
    const auto yes = [](bool v) { return v ? "true" : "false"; };
    o << "; Realistic engine and clutch (needs the clutch hook, see mt.log).\n"
         "[engine]\n"
      << "direct_clutch = " << yes(c.direct_clutch) << "   ; the pedal is the clutch; false: the game may slip it further\n"
      << "slip_clutch = " << yes(c.slip_clutch) << "     ; needs direct_clutch; false: the game matches the revs\n"
      << "clutch_bite = " << number(c.clutch_bite) << "     ; 0..0.9, pedal travel before the clutch grips\n"
      << "clutch_sync_time = " << number(c.clutch_sync_time) << " ; seconds to pull 2000 rpm together: lower is harsher\n"
      << "flywheel = " << number(c.flywheel) << "         ; 1..5, how hard a downshift without a blip hits\n"
      << "downshift_time = " << number(c.downshift_time) << "   ; 0.05..2 seconds to drag the revs up 2000 rpm after a downshift without a blip\n"
      << "drift_momentum = " << number(c.drift_momentum) << "   ; 0..1, how well revs and wheelspin last off the gas in a drift; 0: as the game\n"
      << "engine_inertia = " << number(c.engine_inertia) << "  ; 0.05..2 kg m2, heavier: longer lurch, harder to stall\n"
      << "stall_lurch = " << number(c.stall_lurch) << "     ; 1..5, how hard the car jumps when it stalls\n"
      << "launch_assist = " << yes(c.launch_assist) << "   ; with gas, slip the clutch as softly as the engine needs; false: all up to you\n"
      << "rev_rise_time = " << number(c.rev_rise_time) << "    ; neutral or clutch in: seconds from idle to the limiter\n"
      << "rev_fall_time = " << number(c.rev_fall_time) << "    ; and back to idle off the throttle\n"
      << "per_car_engine = " << yes(c.per_car_engine) << "  ; every car has an engine, clutch and lever like the real one; what is set here is for an ordinary one\n"
      << "real_gears = " << yes(c.real_gears) << "      ; the gears of a real manual box; false: the game's own\n"
      << "coast_sound = " << number(c.coast_sound) << "      ; 0..1, engine sound off the throttle in gear; 0: the game's own\n"
      << "engine_braking = " << number(c.engine_braking) << "   ; 0..2, how hard the engine holds the car back off the gas; 0: as the game\n"
      << "hold_gear = " << yes(c.hold_gear) << "       ; leave out the game's automatic shifts\n"
      << "rollback = " << yes(c.rollback) << "        ; no automatic parking brake: roll on hills in neutral or clutch in\n"
      << "burnout = " << yes(c.burnout) << "         ; full brake + throttle at a standstill\n"
      << "key_throttle_ramp = " << yes(c.key_throttle_ramp) << " ; ease a throttle key in and out\n\n";
    const Feel& k = c.other_feel;
    o << "; The same settings for driving with the keyboard; those above are for the controller.\n"
         "[keyboard]\n"
      << "auto_clutch = " << yes(k.auto_clutch) << "\n"
      << "stalling = " << yes(k.stalling) << "\n"
      << "clutchless_shifts = " << yes(k.clutchless_shifts) << "\n"
      << "lever_grind = " << yes(k.lever_grind) << "\n"
      << "straight_to_first = " << yes(k.straight_to_first) << "\n"
      << "ignore_extra_tap = " << yes(k.ignore_extra_tap) << "\n"
      << "reverse_to_first = " << yes(k.reverse_to_first) << "\n"
      << "start_with_gas = " << yes(k.start_with_gas) << "\n"
      << "launch_assist = " << yes(k.launch_assist) << "\n"
      << "clutch_button_time = " << number(k.clutch_button_time) << "\n"
      << "clutch_sync_time = " << number(k.clutch_sync_time) << "\n"
      << "stall_lurch = " << number(k.stall_lurch) << "\n"
      << "engine_inertia = " << number(k.engine_inertia) << "\n"
      << "flywheel = " << number(k.flywheel) << "\n"
      << "downshift_time = " << number(k.downshift_time) << "\n\n";
    o << overrides(game_sections(c), game_sections(default_config()));
    o << "[hud]\n"
      << "enabled = " << (c.hud.enabled ? "true" : "false") << "\n"
      << "style = " << gauge_look_name(c.hud.look) << " ; auto | modern | sport | muscle | classic | 80s | 90s | offroad | truck | bike | race | minimal, auto picks one for each kind of vehicle\n"
      << "x = " << number(c.hud.x) << "\n"
      << "y = " << number(c.hud.y) << "\n"
      << "scale = " << number(c.hud.scale) << "\n"
      << "game_menus = " << game_menus_name(c.hud.game_menus) << " ; auto | edge | centred, where the game shows the phone and D-pad menus on an ultrawide screen\n"
      << "mph = " << (c.hud.mph ? "true" : "false") << "\n"
      << "shift_notice = " << (c.hud.shift_notice ? "true" : "false") << " ; the gauge lights up after a shift: green matched, blue revs too low, orange too high\n"
      << "inputs = " << (c.hud.inputs ? "true" : "false") << " ; shows your pedals and shift buttons beside the gauge\n"
      << "hdr_nits = " << number(c.hud.hdr_nits) << " ; brightness of white with HDR on\n";
    return o.str();
}
