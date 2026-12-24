#include "menu/pages.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace menu {
namespace {

constexpr float kComboSeconds = 0.2f;
constexpr float kRepeatDelay = 0.4f, kRepeatEvery = 0.09f;

std::string readable(std::string text) {
    // "PAD_RIGHT" -> "D-pad right", "LSHIFT" -> "Left Shift", ...
    static const std::pair<const char*, const char*> names[]{
        {"PAD_UP", "D-pad up"}, {"PAD_DOWN", "D-pad down"}, {"PAD_LEFT", "D-pad left"}, {"PAD_RIGHT", "D-pad right"},
        {"PAD_START", "Menu"}, {"PAD_BACK", "View"}, {"LSHIFT", "Left Shift"}, {"RSHIFT", "Right Shift"},
        {"LCTRL", "Left Ctrl"}, {"RCTRL", "Right Ctrl"}, {"LALT", "Left Alt"}, {"RALT", "Right Alt"}};
    for (const auto& [from, to] : names) if (text == from) return to;
    return text.rfind("PAD_", 0) == 0 ? text.substr(4) : text;
}

std::string keys_text(const std::vector<keys::Binding>& bindings) {
    std::string out;
    for (const auto& b : bindings) {
        if (!out.empty()) out += "  /  ";
        out += readable(keys::format_list({b}));
    }
    return out.empty() ? "Not set" : out;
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
    page.items.push_back(toggle("Manual Transmission", "Shift gears yourself in every car you drive.",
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
    page.items.push_back(link("Driving Feel", "How the clutch, engine and sound respond.", kFeel));
    page.items.push_back(link("Gauge", "The rev counter shown while you drive.", kHud));
    page.items.push_back(link("Controls", "The buttons for shifting, clutch and starting the engine.", kControls));
    if (config.developer_tools) // the last one: Menu::update counts on it
        page.items.push_back(link("Developer", "Mapping, recordings and diagnostics.", kDeveloper));
    return page;
}

Page feel_page() {
    Page page{"Driving Feel", {}};
    auto& items = page.items;
    items.push_back(slider("Clutch Release", "Seconds for the clutch to come back in after you let go of the button.",
        [](Config& c) -> float& { return c.clutch_button_time; }, 0.0f, 0.5f, 0.05f, "%.2f s"));
    items.push_back(slider("Clutch Grab", "How quickly the clutch pulls engine and wheels together. Lower is harsher.",
        [](Config& c) -> float& { return c.clutch_sync_time; }, 0.05f, 0.6f, 0.05f, "%.2f s"));
    items.push_back(slider("Stall Lurch", "How hard the car jumps when the engine stalls.",
        [](Config& c) -> float& { return c.stall_lurch; }, 1.0f, 5.0f, 0.5f, "%.1f"));
    items.push_back(slider("Engine Weight", "A heavier engine is harder to stall when you pull away.",
        [](Config& c) -> float& { return c.engine_inertia; }, 0.1f, 0.8f, 0.05f, "%.2f"));
    items.push_back(slider("Downshift Kick", "How hard a downshift without a throttle blip hits.",
        [](Config& c) -> float& { return c.flywheel; }, 1.0f, 5.0f, 0.5f, "%.1f"));
    items.push_back(slider("Downshift Drag", "Seconds the revs take to be dragged up after a downshift without a blip.",
        [](Config& c) -> float& { return c.downshift_time; }, 0.1f, 0.8f, 0.05f, "%.2f s"));
    items.push_back(slider("Drift Momentum", "How long the wheels keep spinning when you lift off in a drift. 0 is the game's own.",
        [](Config& c) -> float& { return c.drift_momentum; }, 0.0f, 1.0f, 0.1f, "%.1f"));
    items.push_back(slider("Revs Rise", "Seconds from idle to the limiter in neutral.",
        [](Config& c) -> float& { return c.rev_rise_time; }, 0.1f, 1.0f, 0.05f, "%.2f s"));
    items.push_back(slider("Revs Fall", "Seconds back to idle off the gas in neutral.",
        [](Config& c) -> float& { return c.rev_fall_time; }, 0.3f, 3.0f, 0.1f, "%.1f s"));
    items.push_back(slider("Coasting Sound", "How loud the engine stays when you coast in gear.",
        [](Config& c) -> float& { return c.coast_sound; }, 0.0f, 1.0f, 0.05f, "%.2f"));
    Item reset{"Reset to Defaults", "Puts everything on this page back."};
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
        c.rev_rise_time = d.rev_rise_time;
        c.rev_fall_time = d.rev_fall_time;
        c.coast_sound = d.coast_sound;
    };
    items.push_back(std::move(reset));
    return page;
}

Page hud_page() {
    Page page{"Gauge", {}};
    page.items.push_back(toggle("Show Gauge", "Shows gear, revs and speed while you drive.",
        [](Config& c) -> bool& { return c.hud.enabled; }));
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
    page.items.push_back(toggle("Speed", "Unit of the speed on the gauge.",
        [](Config& c) -> bool& { return c.hud.mph; }, "mph", "km/h"));
    page.items.push_back(toggle("Match Colour", "Lights up the gauge after a shift. Green: matched. Blue: revs too low. Orange: too high.",
        [](Config& c) -> bool& { return c.hud.shift_notice; }));
    const auto off = [](const Config& c) { return !c.hud.enabled; };
    for (std::size_t i = 1; i < page.items.size(); ++i) page.items[i].dim = off;
    return page;
}

Page controls_page() {
    Page page{"Controls", {}};
    const auto add = [&page](const char* label, const char* help, std::vector<keys::Binding> Bindings::*list) {
        Item item{label, std::string(help) + " Change it in mt.ini."};
        item.value = [list](const Config& c) { return keys_text(c.bindings.*list); };
        page.items.push_back(std::move(item));
    };
    add("Shift Up", "Next gear.", &Bindings::shift_up);
    add("Shift Down", "Previous gear, then neutral and reverse.", &Bindings::shift_down);
    add("Clutch", "Hold it while you shift, start or stop.", &Bindings::clutch);
    add("Neutral", "Straight into neutral.", &Bindings::neutral);
    add("Start Engine", "With the clutch in, or in neutral.", &Bindings::engine_start);
    page.items.push_back(slider("Rumble", "Feel the clutch bite, a struggling engine and missed shifts in the controller. 0 is off.",
        [](Config& c) -> float& { return c.rumble; }, 0.0f, 1.0f, 0.1f, "%.1f"));
    return page;
}

Page build(const Place& place, const ScanSettings& scan, const Config& config, const mod::DebugState& state) {
    if (place.page >= kDeveloper) return dev_page(place, scan, state);
    switch (place.page) {
    case kFeel: return feel_page();
    case kHud: return hud_page();
    case kControls: return controls_page();
    default: return main_page(config);
    }
}

} // namespace

Item link(std::string label, std::string help, int page) {
    Item item{std::move(label), std::move(help)};
    item.page = page;
    return item;
}

bool Menu::Combo::update(std::uint16_t pad, std::uint16_t buttons, float dt) {
    held = buttons && (pad & buttons) == buttons;
    time = held ? time + dt : 0.0f;
    if (!held) done = false;
    if (!held || done || time < kComboSeconds) return false;
    done = true;
    return true;
}

bool Menu::shows_candidates() const noexcept {
    return is_open() && (stack_.back().page == kCandidates || stack_.back().page == kCandidate);
}

void Menu::close() { stack_.clear(); }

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
    const bool combo_pressed = open_combo_.update(input.pad, input.open_combo, dt);
    const bool dev_combo_pressed = dev_combo_.update(input.pad, config.developer_tools ? input.open_dev_combo : 0, dt);
    const bool combo = open_combo_.held || dev_combo_.held;

    // The settings file can take the developer pages away while one is open.
    if (!config.developer_tools && stack_.size() > 1 && stack_[1].page >= kDeveloper) stack_.resize(1);

    if (!allowed) {
        close();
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
        if (act & kUp) cursor = (cursor + count - 1) % count;
        else if (act & kDown) cursor = (cursor + 1) % count;
        else if (act & kB) stack_.pop_back();
        else {
            const auto& item = page.items[static_cast<std::size_t>(cursor)];
            const int direction = act & kLeft ? -1 : act & kRight ? 1 : 0;
            const bool worked = act & kA || (direction && item.adjustable);
            if (act & kA && item.page >= 0) stack_.push_back({item.page, 0, item.field, item.spec});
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
        if (item.fill) row.fill = item.fill(config);
        row.adjustable = item.adjustable || (item.change && !item.select_only);
        row.opens = item.page >= 0;
        row.dim = item.dim && item.dim(config);
        view.rows.push_back(std::move(row));
    }
    return view;
}

} // namespace menu
