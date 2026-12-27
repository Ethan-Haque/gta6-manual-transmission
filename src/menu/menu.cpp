#include "menu/pages.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <tuple>

namespace menu {
namespace {

constexpr float kComboSeconds = 0.2f;
constexpr float kListenSeconds = 5.0f, kSettleSeconds = 0.05f;
constexpr float kRepeatDelay = 0.4f, kRepeatEvery = 0.09f;

using keys::display_name;

std::string keys_text(const std::vector<keys::Binding>& bindings) {
    const auto text = keys::display_list(bindings, "  /  ");
    return text.empty() ? "Not set" : text;
}

Item toggle(std::string label, std::string help, std::function<bool&(Config&)> field, const char* on = "On", const char* off = "Off") {
    Item item{std::move(label), std::move(help)};
    item.value = [field, on, off](const Config& c) { return std::string(field(const_cast<Config&>(c)) ? on : off); };
    item.change = [field](Config& c, int) { field(c) = !field(c); };
    return item;
}

Item slider(std::string label, std::string help, std::function<float&(Config&)> field, float low, float high, float step,
            const char* format) {
    Item item{std::move(label), std::move(help)};
    item.value = [field, format](const Config& c) {
        char text[32];
        std::snprintf(text, sizeof(text), format, field(const_cast<Config&>(c)));
        return std::string(text);
    };
    item.change = [field, low, high, step](Config& c, int direction) {
        auto& value = field(c);
        value = std::clamp(std::round((value + step * static_cast<float>(direction)) / step) * step, low, high);
    };
    item.fill = [field, low, high](const Config& c) {
        return std::clamp((field(const_cast<Config&>(c)) - low) / (high - low), 0.0f, 1.0f);
    };
    return item;
}

// What a key or button can be bound to on the controls pages. The throttle is the game's.
struct Action {
    std::string label;
    std::vector<keys::Binding>* list;
};

std::string gear_name(std::size_t gear) { return gear == 0 ? "Reverse" : "Gear " + std::to_string(gear); }

std::vector<Action> driving_actions(Bindings& b) {
    std::vector<Action> out{{"Shift Up", &b.shift_up}, {"Shift Down", &b.shift_down}, {"Clutch", &b.clutch},
        {"Neutral", &b.neutral}, {"Start Engine", &b.engine_start}, {"Handbrake", &b.handbrake},
        {"the on/off key", &b.toggle_mod}};
    for (std::size_t i = 0; i < b.gears.size(); ++i) out.push_back({gear_name(i), &b.gears[i]});
    return out;
}

bool contains(const std::vector<keys::Binding>& list, const keys::Binding& b) {
    return std::find(list.begin(), list.end(), b) != list.end();
}

// Why this one cannot be a driving control, empty if it can.
std::string refusal(const Bindings& b, const keys::Binding& wanted) {
    static const auto menu_keys = keys::parse_list("UP, DOWN, LEFT, RIGHT, ENTER, PAD_START");
    if (contains(menu_keys, wanted) || (wanted.kind == keys::Kind::Key && (contains(b.open_menu, wanted) || contains(b.toggle_panel, wanted))))
        return display_name(wanted) + " belongs to the menu.";
    if (contains(b.game_buttons, wanted)) return display_name(wanted) + " gives you the game's own buttons.";
    if (contains(b.throttle, wanted)) return display_name(wanted) + " is the throttle.";
    return {};
}

// Replaces what the same device had for this action; the other devices keep their own. Returns what to tell the player.
std::string set_binding(Bindings& bindings, std::vector<keys::Binding>& list, const keys::Binding& wanted) {
    std::string note;
    for (auto& action : driving_actions(bindings))
        if (action.list != &list && std::erase(*action.list, wanted) > 0) note = "Taken from " + action.label + ".";
    const auto device = keys::device(wanted);
    std::erase_if(list, [device](const keys::Binding& b) { return keys::device(b) == device; });
    list.insert(std::find_if(list.begin(), list.end(), [device](const keys::Binding& b) { return keys::device(b) > device; }), wanted);
    return note;
}

int preset_of(const Feel& f) {
    for (std::size_t i = 0; i < feel_presets().size(); ++i)
        if (feel_presets()[i].matches(f)) return static_cast<int>(i);
    return -1;
}

std::string preset_name(const Config& c, bool keyboard) {
    const int i = preset_of(feel_of(c, keyboard));
    return i < 0 ? "Custom" : feel_presets()[static_cast<std::size_t>(i)].name;
}

const char* device_name(const Config& c) { return c.keyboard_active ? "Keyboard" : "Controller"; }

Item preset_item(bool keyboard) {
    Item item{keyboard ? "Keyboard Preset" : "Controller Preset",
        "The car is the same. Easy smooths out what you miss and helps you pull away, Hardcore leaves it all to you."};
    item.value = [keyboard](const Config& c) { return preset_name(c, keyboard); };
    item.change = [keyboard](Config& c, int direction) {
        Feel f = feel_of(c, keyboard);
        const int count = static_cast<int>(feel_presets().size()), now = preset_of(f);
        const int next = now < 0 ? (direction < 0 ? count - 1 : 0) : (now + (direction < 0 ? count - 1 : 1)) % count;
        feel_presets()[static_cast<std::size_t>(next)].apply(f);
        set_feel(c, keyboard, f);
    };
    return item;
}

struct Spot { const char* name; float x, y; };
constexpr Spot kSpots[]{{"Bottom right", 0.86f, 0.78f}, {"Bottom centre", 0.46f, 0.78f}, {"Top right", 0.86f, 0.04f}};

int spot_of(const Config& c) {
    for (int i = 0; i < 3; ++i)
        if (std::fabs(c.hud.x - kSpots[i].x) < 0.005f && std::fabs(c.hud.y - kSpots[i].y) < 0.005f) return i;
    return -1;
}

Page main_page(const Config& config) {
    Page page{"Manual Transmission", {}};
    const auto off = [](const Config& c) { return !c.enabled; };
    page.items.push_back(toggle("Manual Mode", "Shift gears yourself in every car you drive.",
        [](Config& c) -> bool& { return c.enabled; }));
    page.items.push_back(toggle("Clutch", "Automatic: just shift, like a sequential gearbox. Manual: work the clutch yourself.",
        [](Config& c) -> bool& { return c.gearbox.auto_clutch; }, "Automatic", "Manual"));
    page.items.push_back(toggle("Stalling", "The engine dies if you let the clutch out without enough gas.",
        [](Config& c) -> bool& { return c.gearbox.stalling; }));
    page.items.push_back(toggle("Launch Assist", "Off: let the clutch out too fast and the engine dies, even with gas. On: some gas is enough.",
        [](Config& c) -> bool& { return c.launch_assist; }));
    page.items.push_back(toggle("Clutchless Shifts", "Off the gas, shift without the clutch: the gear goes in when the revs match. Blip to shift down.",
        [](Config& c) -> bool& { return c.gearbox.clutchless_shifts; }));
    page.items[1].dim = off;
    const auto no_clutch = [](const Config& c) { return !c.enabled || c.gearbox.auto_clutch; };
    page.items[2].dim = no_clutch;
    page.items[4].dim = [](const Config& c) { return !c.enabled || c.gearbox.auto_clutch || !c.direct_clutch || !c.slip_clutch; };
    page.items[3].dim = [](const Config& c) { return !c.enabled || c.gearbox.auto_clutch || !c.gearbox.stalling; };
    Item feel = link("Driving Feel", "How the car responds. The keyboard and the controller each keep their own feel, clutch and stalling.", kFeel);
    feel.value = [](const Config& c) { return std::string(device_name(c)) + ": " + preset_name(c, c.keyboard_active); };
    page.items.push_back(std::move(feel));
    page.items.push_back(link("Gauge", "The rev counter shown while you drive.", kHud));
    page.items.push_back(link("Controls", "The buttons for shifting, clutch and starting the engine.", kControls));
    page.items.push_back(link("How to Drive", "What to press and when, and short tips while you drive.", kHelp));
    if (config.developer_tools) // the last one: Menu::update counts on it
        page.items.push_back(link("Developer", "Mapping, recordings and diagnostics.", kDeveloper));
    return page;
}

Page feel_page(const Config& config) {
    Page page{std::string("Driving Feel: ") + device_name(config), {}}; // the rest of the page is for the device in use
    auto& items = page.items;
    items.push_back(preset_item(false));
    items.push_back(preset_item(true));
    items.push_back(slider("Clutch Release Time", "Seconds for the clutch to come back in after you let go of the button.",
        [](Config& c) -> float& { return c.clutch_button_time; }, 0.0f, 0.5f, 0.05f, "%.2f s"));
    items.push_back(slider("Clutch Grab Time", "How long the clutch takes to pull engine and wheels together. Lower is harsher.",
        [](Config& c) -> float& { return c.clutch_sync_time; }, 0.05f, 0.6f, 0.05f, "%.2f s"));
    items.push_back(slider("Stall Lurch", "How hard the car jumps when the engine stalls.",
        [](Config& c) -> float& { return c.stall_lurch; }, 1.0f, 5.0f, 0.5f, "%.1f"));
    items.push_back(slider("Engine Weight", "A heavier engine is harder to stall when you pull away.",
        [](Config& c) -> float& { return c.engine_inertia; }, 0.1f, 0.8f, 0.05f, "%.2f"));
    items.push_back(slider("Downshift Kick", "How hard a downshift without a throttle blip hits.",
        [](Config& c) -> float& { return c.flywheel; }, 1.0f, 5.0f, 0.5f, "%.1f"));
    items.push_back(slider("Downshift Drag Time", "Seconds the revs take to be dragged up after a downshift without a blip.",
        [](Config& c) -> float& { return c.downshift_time; }, 0.1f, 0.8f, 0.05f, "%.2f s"));
    items.push_back(slider("Drift Momentum", "How long the wheels keep spinning when you lift off in a drift. 0 is the game's own.",
        [](Config& c) -> float& { return c.drift_momentum; }, 0.0f, 1.0f, 0.1f, "%.1f"));
    items.push_back(slider("Engine Braking", "How hard the engine slows the car off the gas, most in low gears. 0 is the game's own.",
        [](Config& c) -> float& { return c.engine_braking; }, 0.0f, 2.0f, 0.1f, "%.1f"));
    items.push_back(slider("Rev Rise Time", "Seconds from idle to the limiter in neutral.",
        [](Config& c) -> float& { return c.rev_rise_time; }, 0.1f, 1.0f, 0.05f, "%.2f s"));
    items.push_back(slider("Rev Fall Time", "Seconds back to idle off the gas in neutral.",
        [](Config& c) -> float& { return c.rev_fall_time; }, 0.3f, 3.0f, 0.1f, "%.1f s"));
    items.push_back(slider("Coasting Sound", "How loud the engine stays when you coast in gear.",
        [](Config& c) -> float& { return c.coast_sound; }, 0.0f, 1.0f, 0.05f, "%.2f"));
    items.push_back(toggle("Cars Feel Different", "On: engine, clutch and gear lever are like the real car's. Off: the same in every car.",
        [](Config& c) -> bool& { return c.per_car_engine; }));
    items.push_back(toggle("Real Gear Ratios", "On: the gears of a real manual gearbox. Off: the game's, often made for an automatic.",
        [](Config& c) -> bool& { return c.real_gears; }));
    items.push_back(toggle("Rushed Shifts Grind", "On: let the clutch out too early and the gear waits until the revs match. Off: it goes in anyway.",
        [](Config& c) -> bool& { return c.gearbox.lever_grind; }));
    items.back().dim = [](const Config& c) { return !c.enabled || c.gearbox.auto_clutch || !c.per_car_engine; };
    Item reset{"Reset to Defaults", "Puts the settings below the presets back. The other device keeps its own clutch and downshift settings."};
    reset.select_only = true;
    reset.change = [](Config& c, int) {
        const Config d;
        c.clutch_button_time = d.clutch_button_time;
        c.clutch_sync_time = d.clutch_sync_time;
        c.stall_lurch = d.stall_lurch;
        c.engine_inertia = d.engine_inertia;
        c.flywheel = d.flywheel;
        c.downshift_time = d.downshift_time;
        c.drift_momentum = d.drift_momentum;
        c.engine_braking = d.engine_braking;
        c.rev_rise_time = d.rev_rise_time;
        c.rev_fall_time = d.rev_fall_time;
        c.coast_sound = d.coast_sound;
        c.per_car_engine = d.per_car_engine;
        c.real_gears = d.real_gears;
        c.gearbox.lever_grind = d.gearbox.lever_grind;
    };
    items.push_back(std::move(reset));
    return page;
}

Page hud_page() {
    Page page{"Gauge", {}};
    page.items.push_back(toggle("Show Gauge", "Shows gear, revs and speed while you drive.",
        [](Config& c) -> bool& { return c.hud.enabled; }));
    Item style{"Style", "Auto gives each kind of vehicle its own gauge. Pick one to have it in all of them."};
    style.value = [](const Config& c) {
        if (c.hud.look == GaugeLook::Offroad) return std::string("Off-road");
        std::string name = gauge_look_name(c.hud.look);
        if (name[0] >= 'a') name[0] = static_cast<char>(name[0] - 'a' + 'A');
        return name;
    };
    style.change = [](Config& c, int direction) {
        c.hud.look = static_cast<GaugeLook>((static_cast<int>(c.hud.look) + (direction < 0 ? kGaugeLooks - 1 : 1)) % kGaugeLooks);
    };
    page.items.push_back(std::move(style));
    page.items.push_back(slider("Size", "Size of the gauge.",
        [](Config& c) -> float& { return c.hud.scale; }, 0.5f, 1.6f, 0.1f, "%.1fx"));
    Item position{"Position", "Where the gauge sits. Set x and y in mt.ini for any other place."};
    position.value = [](const Config& c) { const int i = spot_of(c); return std::string(i < 0 ? "Custom" : kSpots[i].name); };
    position.change = [](Config& c, int direction) {
        const int now = spot_of(c);
        const auto& spot = kSpots[now < 0 ? 0 : (now + (direction < 0 ? 2 : 1)) % 3];
        c.hud.x = spot.x;
        c.hud.y = spot.y;
    };
    page.items.push_back(std::move(position));
    page.items.push_back(toggle("Speed Unit", "Unit for the speed on the gauge.",
        [](Config& c) -> bool& { return c.hud.mph; }, "mph", "km/h"));
    const std::size_t inputs = page.items.size();
    page.items.push_back(toggle("Show Inputs", "Shows your pedals and shift buttons beside the gauge, for example in a video.",
        [](Config& c) -> bool& { return c.hud.inputs; }));
    page.items.push_back(toggle("Shift Feedback", "The gauge lights up to show how well you matched the revs. Green: matched. Blue: too low. Orange: too high.",
        [](Config& c) -> bool& { return c.hud.shift_notice; }));
    const auto off = [](const Config& c) { return !c.hud.enabled; };
    for (std::size_t i = 1; i < page.items.size(); ++i)
        if (i != inputs) page.items[i].dim = off; // they show without the gauge as well
    return page;
}

void add_binding(Page& page, std::string label, const char* help, std::function<std::vector<keys::Binding>&(Bindings&)> list) {
    Item item{std::move(label), std::string(help) + " Select to change it."};
    item.value = [list](const Config& c) { return keys_text(list(const_cast<Config&>(c).bindings)); };
    item.glyphs = [list](const Config& c) { return keys::glyph_list(list(const_cast<Config&>(c).bindings), "  "); };
    item.binding = std::move(list);
    page.items.push_back(std::move(item));
}

Item game_buttons_item() {
    const auto name = [](const char* pad) { return display_name(*keys::parse_one(pad)); };
    Item item{"Game Buttons", "In a car, the other buttons are the game's while you hold it: hold " + name("PAD_LB") +
        " for the weapons, tap " + name("PAD_B") + " for the headlights, " + name("PAD_X") + " hits someone beside the car."};
    item.value = [](const Config& c) {
        const auto& layer = c.bindings.game_buttons;
        return layer.empty() ? std::string("Not set") : "Hold " + keys_text(layer);
    };
    item.glyphs = [](const Config& c) {
        const auto text = keys::glyph_list(c.bindings.game_buttons, "  ");
        return text.empty() ? text : "Hold " + text;
    };
    return item;
}

Page controls_page() {
    Page page{"Controls", {}};
    add_binding(page, "Shift Up", "Next gear.", [](Bindings& b) -> auto& { return b.shift_up; });
    add_binding(page, "Shift Down", "Previous gear, then neutral and reverse.", [](Bindings& b) -> auto& { return b.shift_down; });
    add_binding(page, "Clutch", "Hold it while you shift, start or stop.", [](Bindings& b) -> auto& { return b.clutch; });
    add_binding(page, "Neutral", "Straight into neutral.", [](Bindings& b) -> auto& { return b.neutral; });
    add_binding(page, "Start Engine", "When it has stalled, with the clutch in or in neutral.", [](Bindings& b) -> auto& { return b.engine_start; });
    add_binding(page, "Handbrake", "Tap it at a standstill to set or release the handbrake. Keep it on the game's own handbrake button.",
        [](Bindings& b) -> auto& { return b.handbrake; });
    page.items.push_back(link("Gear Keys", "A key or button for each gear, to skip the ones between.", kGears));
    page.items.push_back(slider("Rumble", "Feel the clutch bite, a struggling engine and missed shifts in the controller. 0 is off.",
        [](Config& c) -> float& { return c.rumble; }, 0.0f, 1.0f, 0.1f, "%.1f"));
    if (on_pengvin()) {
        page.items.push_back(slider("Trigger Effects", "Feel the clutch, a struggling engine and the rev limit in a DualSense's gas trigger. 0 leaves the trigger to the game.",
            [](Config& c) -> float& { return c.trigger_effects; }, 0.0f, 1.0f, 0.1f, "%.1f"));
        page.items.push_back(slider("Tyre Slip Effect", "How strongly the gas trigger shakes when the tyres spin or the car drifts. 0 is off.",
            [](Config& c) -> float& { return c.trigger_tyres; }, 0.0f, 1.0f, 0.1f, "%.1f"));
        page.items.back().dim = [](const Config& c) { return !(c.trigger_effects > 0.0f); };
    }
    Item reset{"Reset Controls", "Puts all keys and buttons back, also the gear keys."};
    reset.select_only = true;
    reset.change = [](Config& c, int) {
        auto defaults = default_config().bindings;
        const auto from = driving_actions(defaults), to = driving_actions(c.bindings);
        for (std::size_t i = 0; i < to.size(); ++i) *to[i].list = *from[i].list;
    };
    page.items.push_back(std::move(reset));
    Item names{"Button Names", "What the controller's buttons are called here. Auto: as on the one that is connected."};
    names.value = [](const Config& c) {
        return std::string(c.button_names == ButtonNames::Xbox ? "Xbox" : c.button_names == ButtonNames::PlayStation ? "PlayStation" : "Auto");
    };
    names.change = [](Config& c, int direction) {
        c.button_names = static_cast<ButtonNames>((static_cast<int>(c.button_names) + (direction < 0 ? 2 : 1)) % 3);
    };
    page.items.push_back(std::move(names));
    page.items.push_back(game_buttons_item());
    return page;
}

// The keys are those of the device in use.
void add_help(Page& page, const char* label, const char* help, std::function<const std::vector<keys::Binding>&(const Bindings&)> list) {
    Item item{label, help};
    item.value = [list](const Config& c) { return keys::display_for(list(c.bindings), c.keyboard_active); };
    item.glyphs = [list = std::move(list)](const Config& c) { return keys::glyphs_for(list(c.bindings), c.keyboard_active, "  "); };
    page.items.push_back(std::move(item));
}

Page help_page(const Config& config) {
    Page page{"How to Drive", {}};
    const bool pedal = !config.gearbox.auto_clutch;
    page.items.push_back(toggle("Driving Lesson", "Tips while you drive, one step at a time. Turn it on to start from the beginning.",
        [](Config& c) -> bool& { return c.lesson; }));
    page.items.back().dim = [](const Config& c) { return !c.enabled; };
    if (pedal) {
        add_help(page, "Clutch", "Hold it to change gear, to start the engine and before you stop.",
            [](const Bindings& b) -> auto& { return b.clutch; });
        add_help(page, "Pull Away", "Clutch in, 1st gear. Give some gas, then let the clutch out.",
            [](const Bindings& b) -> auto& { return b.throttle; });
    } else {
        add_help(page, "Pull Away", "Shift into 1st gear and give gas. The clutch works by itself.",
            [](const Bindings& b) -> auto& { return b.throttle; });
    }
    add_help(page, "Shift Up", pedal ? "Clutch in, shift, clutch out. The gauge turns red when it is time." : "The gauge turns red when it is time.",
        [](const Bindings& b) -> auto& { return b.shift_up; });
    add_help(page, "Shift Down", pedal ? "Slow down. Clutch in, shift, tap the gas until the revs reach the ring on the gauge, clutch out." : "Slow down first.",
        [](const Bindings& b) -> auto& { return b.shift_down; });
    if (pedal)
        add_help(page, "Stop", "Hold the clutch and brake. Once you stand, shift down until the gauge shows N. Then you can let go of the clutch.",
            [](const Bindings& b) -> auto& { return b.shift_down; });
    add_help(page, "Reverse", "Nearly stop, then shift down past 1st gear and neutral.",
        [](const Bindings& b) -> auto& { return b.shift_down; });
    add_help(page, "Handbrake", "Tap it while you stand to set or release it. It is on after you get out, and comes off as you pull away.",
        [](const Bindings& b) -> auto& { return b.handbrake; });
    if (pedal)
        add_help(page, "Restart Engine", "If it stalled: hold the clutch, or go to neutral, and start it again.",
            [](const Bindings& b) -> auto& { return b.engine_start; });
    Item open{"Open This Menu", "On the controller, hold the first button and press the second. Only in a car."};
    open.value = [](const Config& c) {
        const auto& b = c.bindings;
        return c.keyboard_active ? keys_text(b.open_menu) : b.open_menu_pad.empty() ? "Not set" : keys::display_list(b.open_menu_pad, " + ");
    };
    open.glyphs = [](const Config& c) {
        return c.keyboard_active ? keys::glyph_list(c.bindings.open_menu, "  ") : keys::glyph_list(c.bindings.open_menu_pad, " + ");
    };
    page.items.push_back(std::move(open));
    page.items.push_back(game_buttons_item());
    return page;
}

Page gears_page() {
    Page page{"Gear Keys", {}};
    for (std::size_t i = 0; i < std::tuple_size_v<decltype(Bindings::gears)>; ++i)
        add_binding(page, gear_name(i), "Straight into this gear. The clutch works as for any shift.",
            [i](Bindings& b) -> auto& { return b.gears[i]; });
    return page;
}

Page build(const Place& place, const ScanSettings& scan, const Config& config, const mod::DebugState& state) {
    if (place.page >= kDeveloper) return dev_page(place, scan, state);
    switch (place.page) {
    case kFeel: return feel_page(config);
    case kHud: return hud_page();
    case kControls: return controls_page();
    case kGears: return gears_page();
    case kHelp: return help_page(config);
    default: return main_page(config);
    }
}

} // namespace

Item link(std::string label, std::string help, int page) {
    Item item{std::move(label), std::move(help)};
    item.page = page;
    return item;
}

bool Menu::Combo::update(const Input& input, std::uint16_t buttons, float dt) {
    held = buttons && (input.pad & buttons) == buttons;
    time = held ? time + dt : 0.0f;
    if (!held) done = false;
    if (!held || done || (time < kComboSeconds && !(buttons & input.layer))) return false;
    done = true;
    return true;
}

bool Menu::shows_candidates() const noexcept {
    return is_open() && (stack_.back().page == kCandidates || stack_.back().page == kCandidate);
}

void Menu::close() {
    stack_.clear();
    note_.clear();
}

// True when a binding changed.
bool Menu::update_listening(const Input& input, float dt, Config& config) {
    listen_time_ += dt;
    if (listen_ == Listen::Drain || listen_ == Listen::Release) {
        // A stuck button must not lock the menu.
        if (!input.held.empty() && listen_time_ < kListenSeconds) return false;
        listen_ = listen_ == Listen::Drain || !input.held.empty() ? Listen::No : Listen::Press;
        listen_time_ = 0.0f;
        return false;
    }
    const auto key = std::find_if(input.held.begin(), input.held.end(), [](const auto& b) { return b.kind == keys::Kind::Key; });
    if (listen_ == Listen::Press) {
        if (input.held.empty()) {
            if (listen_time_ >= kListenSeconds) listen_ = Listen::No;
            return false;
        }
        heard_ = key != input.held.end() ? *key : input.held.front();
        listen_ = Listen::Settle;
        listen_time_ = 0.0f;
        return false;
    }
    if (key != input.held.end()) heard_ = *key;
    if (listen_time_ < kSettleSeconds) return false;
    listen_ = Listen::Drain;
    listen_time_ = 0.0f;
    static const auto cancel = keys::parse_one("BACKSPACE");
    if (heard_ == *cancel) return false;
    note_ = refusal(config.bindings, heard_);
    if (!note_.empty()) return false;
    const Page page = build(stack_.back(), scan_, config, {});
    auto& list = page.items[static_cast<std::size_t>(stack_.back().cursor)].binding(config.bindings);
    if (heard_.kind == keys::Kind::Wheel && &list == &config.bindings.clutch) {
        note_ = "The clutch needs something you can hold.";
        return false;
    }
    note_ = set_binding(config.bindings, list, heard_);
    return true;
}

Menu::Result Menu::update(const Input& input, float dt, bool allowed, Config& config, const mod::DebugState& state) {
    Result result;

    // The last device used decides which buttons count and which hints show.
    std::uint16_t from_keys{};
    if (input.up) from_keys |= kUp;
    if (input.down) from_keys |= kDown;
    if (input.left) from_keys |= kLeft;
    if (input.right) from_keys |= kRight;
    if (input.select) from_keys |= kA;
    if (input.back) from_keys |= kB;
    if (from_keys) pad_mode_ = false;
    else if (input.pad & kDirections) pad_mode_ = true;
    const std::uint16_t now = pad_mode_ ? static_cast<std::uint16_t>(input.pad & (kDirections | kA | kB)) : from_keys;
    const auto pressed = static_cast<std::uint16_t>(now & ~held_);
    held_ = now;

    const bool open_pressed = input.open_key && !open_key_held_;
    open_key_held_ = input.open_key;
    const bool dev_key_pressed = input.open_dev_key && !dev_key_held_ && config.developer_tools;
    dev_key_held_ = input.open_dev_key;
    const bool combo_pressed = open_combo_.update(input, input.open_combo, dt);
    const bool dev_combo_pressed = dev_combo_.update(input, config.developer_tools ? input.open_dev_combo : 0, dt);
    const bool combo = open_combo_.held || dev_combo_.held;

    // The settings file can take the developer pages away while one is open.
    if (!config.developer_tools && stack_.size() > 1 && stack_[1].page >= kDeveloper) stack_.resize(1);

    if (!allowed) {
        close();
        listen_ = Listen::No;
    } else if (listening()) {
        result.changed = update_listening(input, dt, config);
    } else if (open_pressed || combo_pressed) {
        if (is_open()) {
            close();
        } else {
            stack_.push_back({kMain});
            pad_mode_ = combo_pressed;
            repeat_ = kRepeatDelay;
        }
    } else if (dev_key_pressed || dev_combo_pressed) {
        if (stack_.size() > 1 && stack_[1].page >= kDeveloper) {
            close();
        } else { // back from there leads to the first page
            Place first{kMain};
            first.cursor = static_cast<int>(main_page(config).items.size()) - 1;
            stack_ = {first, {kDeveloper}};
            pad_mode_ = dev_combo_pressed;
            repeat_ = kRepeatDelay;
        }
    } else if (is_open()) {
        // Holding a direction repeats it.
        std::uint16_t act = pressed;
        if (pressed & kDirections) repeat_ = kRepeatDelay;
        else if (now & kDirections && !combo) {
            repeat_ -= dt;
            if (repeat_ <= 0.0f) { act |= now & kDirections; repeat_ = kRepeatEvery; }
        }
        const Page page = build(stack_.back(), scan_, config, state);
        auto& cursor = stack_.back().cursor;
        const int count = static_cast<int>(page.items.size());
        cursor = std::clamp(cursor, 0, count - 1); // live lists get shorter
        if (act & (kUp | kDown | kA | kB)) note_.clear();
        if (act & kUp) cursor = (cursor + count - 1) % count;
        else if (act & kDown) cursor = (cursor + 1) % count;
        else if (act & kB) stack_.pop_back();
        else {
            const auto& item = page.items[static_cast<std::size_t>(cursor)];
            const int direction = act & kLeft ? -1 : act & kRight ? 1 : 0;
            const bool worked = act & kA || (direction && item.adjustable);
            if (act & kA && item.binding) {
                listen_ = Listen::Release;
                listen_time_ = 0.0f;
            }
            else if (act & kA && item.page >= 0) stack_.push_back({item.page, 0, item.field, item.spec});
            else if (item.tune && worked) item.tune(scan_, direction);
            else if (item.act && worked) {
                result.action = item.act(direction);
                if (result.action && item.closes) close();
            }
            else if (item.change && ((direction && !item.select_only) || (act & kA && !item.fill))) {
                item.change(config, direction);
                result.changed = true;
            }
        }
    }

    std::uint16_t wanted{};
    if (is_open()) {
        wanted = kDirections;
        // With the keyboard A and B can also be driving keys: take them only from the menu's own keys.
        if (pad_mode_) wanted |= kA | kB | kX | kY;
        else wanted |= static_cast<std::uint16_t>((input.select ? kA : 0) | (input.back ? kB : 0));
    }
    if (listening()) wanted = 0xFFFF; // any of them can be the new one
    if (open_combo_.held && allowed) wanted |= input.open_combo;
    if (dev_combo_.held && allowed) wanted |= input.open_dev_combo;
    captured_ = static_cast<std::uint16_t>(allowed ? wanted | (captured_ & input.pad) : 0);
    return result;
}

View Menu::view(const Config& config, const mod::DebugState& state) const {
    View view;
    if (!is_open()) return view;
    const Page page = build(stack_.back(), scan_, config, state);
    view.open = true;
    view.pad = pad_mode_;
    view.title = page.title;
    view.cursor = std::clamp(stack_.back().cursor, 0, static_cast<int>(page.items.size()) - 1);
    view.depth = static_cast<int>(stack_.size()) - 1;
    for (const auto& item : page.items) {
        Row row;
        row.label = item.label;
        row.help = item.help;
        if (item.value) row.value = item.value(config);
        if (item.glyphs) row.glyphs = item.glyphs(config);
        if (item.fill) row.fill = item.fill(config);
        row.adjustable = item.adjustable || (item.change && !item.select_only);
        row.opens = item.page >= 0;
        row.dim = item.dim && item.dim(config);
        view.rows.push_back(std::move(row));
    }
    auto& selected = view.rows[static_cast<std::size_t>(view.cursor)];
    if (!note_.empty()) selected.help = note_;
    if (listening() && listen_ != Listen::Drain) {
        selected.value = "Press a key or button";
        selected.glyphs.clear();
        selected.help = "Backspace cancels.";
    }
    return view;
}

} // namespace menu
