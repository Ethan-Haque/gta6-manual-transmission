#include "menu/pages.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace menu {
namespace {

using Kind = DevAction::Kind;
using mod::DebugState;
using mod::Field;

constexpr const char* kFieldLabels[mod::kFieldCount]{"Gear", "Next Gear", "RPM", "Clutch", "Top Gear", "Throttle"};
constexpr const char* kFieldHints[mod::kFieldCount]{
    "u8, i8 or i32. Scan Equal 1 at a standstill, drive to 2nd, Equal 2, and so on.",
    "Like the gear, but changes a moment before it does.",
    "f32, about 0.2 at idle. Rises with the gas at a standstill: Increased, then Decreased.",
    "f32 from 0 to 1. Drops briefly during each automatic shift.",
    "u8, the same all the time, often 5 or 6. Try Equal 6 in a sports car.",
    "f32 from 0 to 1, follows your gas. Cuts the drive if there is no clutch."};
constexpr double kSteps[]{0.01, 0.05, 0.1, 1.0, 10.0, 100.0};
constexpr int kStepCount = 6;

std::string number(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.4g", value);
    return text;
}

Item info(std::string label, std::string value, std::string help = {}) {
    Item item{std::move(label), std::move(help)};
    item.value = [value = std::move(value)](const Config&) { return value; };
    return item;
}

// For text that may not fit in the row: the help line shows all of it.
Item long_info(std::string label, const std::string& value) { return info(std::move(label), value, value); }

Item button(std::string label, std::string help, DevAction action, bool enabled = true) {
    Item item{std::move(label), std::move(help)};
    item.act = [action, enabled](int direction) {
        return enabled && direction == 0 ? std::optional(action) : std::nullopt;
    };
    if (!enabled) item.dim = [](const Config&) { return true; };
    return item;
}

double step_for(const ScanSettings& scan, ValueType type) {
    const double step = kSteps[scan.step];
    return type == ValueType::F32 ? step : std::max(1.0, step);
}

Item step_row(const ScanSettings& scan) {
    Item item = info("Step", number(kSteps[scan.step]), "How much left and right change a value. Whole numbers move by at least 1.");
    item.adjustable = true;
    item.tune = [](ScanSettings& s, int direction) { s.step = (s.step + (direction < 0 ? kStepCount - 1 : 1)) % kStepCount; };
    return item;
}

Item value_row(const char* label, const char* help, const ScanSettings& scan, double ScanSettings::*value) {
    Item item = info(label, number(scan.*value), help);
    item.adjustable = true;
    item.tune = [value](ScanSettings& s, int direction) {
        s.*value = std::round((s.*value + step_for(s, s.type) * direction) * 100.0) / 100.0;
    };
    return item;
}

const mod::FreezeView* frozen(const DebugState& state, const FieldSpec& spec) {
    for (const auto& f : state.freezes) if (f.spec == spec) return &f;
    return nullptr;
}

// Left and right change a frozen value, select lets it go.
Item frozen_row(std::string label, const mod::FreezeView& f, const ScanSettings& scan) {
    Item item = info(std::move(label), number(f.value), "Written every frame. Left and right change it, select unfreezes it.");
    item.adjustable = true;
    item.act = [f, step = step_for(scan, f.spec.type)](int direction) {
        DevAction action{direction ? Kind::Freeze : Kind::Unfreeze};
        action.spec = f.spec;
        action.a = f.value + step * direction;
        return std::optional(action);
    };
    return item;
}

Page developer_page(const DebugState& state) {
    Page page{"Developer", {}};
    auto& items = page.items;
    const bool car = state.vehicle_object != 0;
    items.push_back(link("Auto-Map", "Finds gear, RPM and clutch while you drive on the game's automatic box.", kAutomap));
    if (state.test_status.empty()) {
        items.push_back(button("Engine Test", car ? "Park on flat, open ground with the engine running, then hands off for about 20 seconds."
            : "Get in a car first.", {Kind::EngineTest}, car));
        items.push_back(button("Record 30 s", car ? "Writes 30 seconds of driving to telemetry.csv." : "Get in a car first.",
            {Kind::Record}, car));
        items.push_back(button("Rumble Test", "Shakes the controller in two ways, one after the other. Note which ones you feel.",
            {Kind::RumbleTest}));
        items.back().closes = true;
        items[1].closes = items[2].closes = true;
    } else {
        items.push_back(button("Stop", state.test_status, {Kind::StopTest}));
    }
    items.push_back(link("Drivetrain Fields", "Where the mod reads and writes the gearbox, with live values.", kFields));
    items.push_back(link("Value Scanner", "Finds a field by hand.", kScanner));
    items.push_back(link("Frozen Values", "Values written every frame, to test a guess.", kFrozen));
    items.push_back(link("Diagnostics", "What the mod is connected to.", kDiagnostics));
    items.push_back(button("Reload mt.ini", "Reads the settings file again.", {Kind::ReloadSettings}));
    return page;
}

Item progress(const char* label, const char* help, int now, int goal) {
    char text[32];
    std::snprintf(text, sizeof(text), "%d / %d", std::min(now, goal), goal);
    Item item = info(label, text, help);
    const float part = std::clamp(static_cast<float>(now) / static_cast<float>(goal), 0.0f, 1.0f);
    item.fill = [part](const Config&) { return part; };
    return item;
}

Page automap_page(const DebugState& state) {
    Page page{"Auto-Map", {}};
    auto& items = page.items;
    if (!state.automap_active) {
        const bool car = state.vehicle_object != 0;
        items.push_back(button("Start", car ? "The menu closes. Drive on the automatic box and follow the checklist, about a minute."
            : "Get in a car as the driver first.", {Kind::AutomapStart}, car));
        items.back().closes = true;
        return page;
    }
    const auto& r = state.automap;
    items.push_back(button("Apply", "Saves what was found. Works once the steps below are done.", {Kind::AutomapApply}, r.ready_to_apply));
    items.push_back(button("Apply Anyway", "Saves it early. Needs at least the gear.", {Kind::AutomapApply}, r.gear.has_value()));
    items.push_back(button("Cancel", "Stops without saving.", {Kind::AutomapStop}));
    items.push_back(progress("Idle", "Sit still and idle for a few seconds.", static_cast<int>(std::min<std::size_t>(r.progress.idle_samples, 20)), 20));
    items.push_back(progress("Highest Gear", "Drive up to 3rd gear or higher.", r.highest_gear_seen, 3));
    items.push_back(progress("Gear Changes", "Change gear 6 times, stop and go again.", r.gear ? r.gear->changes : 0, 6));
    const auto pick = [&](const char* label, const std::optional<re::AutomapPick>& p, const char* note = "") {
        if (!p) { items.push_back(info(label, "Not found yet")); return; }
        char help[96];
        std::snprintf(help, sizeof(help), "Score %.2f, now %.3g.%s", p->score, p->value, note);
        items.push_back(info(label, format_field_spec(p->spec), help));
    };
    pick("Gear", r.gear);
    pick("Next Gear", r.next_gear);
    pick("RPM", r.rpm);
    pick("Clutch", r.clutch, r.clutch_inverted ? " Inverted: 0 is engaged." : "");
    pick("Throttle", r.throttle);
    if (!r.gear_copies.empty()) {
        std::string copies;
        for (const auto& copy : r.gear_copies) copies += (copies.empty() ? "" : ", ") + format_field_spec(copy);
        items.push_back(long_info("Gear Copies", copies));
    }
    char text[160];
    std::snprintf(text, sizeof(text), "%.0f s, %zu samples. Candidates left: gear %zu, rpm %zu, clutch %zu.", r.progress.seconds,
        r.progress.samples, r.progress.gear_candidates, r.progress.rpm_candidates, r.progress.clutch_candidates);
    items.push_back(long_info("Recording", text));
    return page;
}

std::string live_value(const DebugState& state, int field) {
    return state.field_known[field] ? number(state.field_values[field]) : "-";
}

Page fields_page(const DebugState& state) {
    Page page{"Drivetrain Fields", {}};
    for (int i = 0; i < mod::kFieldCount; ++i) {
        const auto& spec = state.field_specs[i];
        Item item = info(kFieldLabels[i], spec.empty() ? "Not mapped" : spec + "  =  " + live_value(state, i), kFieldHints[i]);
        item.page = kField;
        item.field = i;
        page.items.push_back(std::move(item));
    }
    return page;
}

Page field_page(const DebugState& state, int field) {
    Page page{std::string("Field: ") + kFieldLabels[field], {}};
    const auto& spec = state.field_specs[field];
    page.items.push_back(info("Location", spec.empty() ? "Not mapped" : spec, kFieldHints[field]));
    page.items.push_back(info("Live Value", live_value(state, field), kFieldHints[field]));
    DevAction clear{Kind::ClearField};
    clear.field = static_cast<Field>(field);
    page.items.push_back(button("Clear", "Forgets this field. Saved to mt.ini at once.", clear, !spec.empty()));
    return page;
}

Page scanner_page(const ScanSettings& scan, const DebugState& state) {
    Page page{"Value Scanner", {}};
    auto& items = page.items;
    const bool car = state.vehicle_object != 0;
    Item type = info("Type", value_type_name(scan.type), "The kind of value a new scan looks for.");
    type.adjustable = true;
    type.tune = [](ScanSettings& s, int direction) {
        constexpr int count = static_cast<int>(ValueType::F32) + 1;
        s.type = static_cast<ValueType>((static_cast<int>(s.type) + (direction < 0 ? count - 1 : 1)) % count);
    };
    items.push_back(std::move(type));
    DevAction start{Kind::ScanStart};
    start.type = scan.type;
    items.push_back(button("New Scan", car ? "Starts over with every value of the car." : "Get in a car as the driver first.", start, car));
    if (!state.scan_active) return page;

    Item list = link("Candidates", "The values still left. Open one to freeze it or use it as a field.", kCandidates);
    char text[96];
    std::snprintf(text, sizeof(text), "%zu", state.scan_count);
    list.value = [count = std::string(text)](const Config&) { return count; };
    items.push_back(std::move(list));
    const auto filter = [&](const char* label, const char* help, re::Filter kind) {
        DevAction action{Kind::ScanFilter};
        action.filter = kind;
        action.a = scan.a;
        action.b = scan.b;
        items.push_back(button(label, help, action, car));
    };
    filter("Changed", "Keeps the values that changed since the last step.", re::Filter::Changed);
    filter("Unchanged", "Keeps the values that stayed the same.", re::Filter::Unchanged);
    filter("Increased", "Keeps the values that went up.", re::Filter::Increased);
    filter("Decreased", "Keeps the values that went down.", re::Filter::Decreased);
    items.push_back(value_row("Value A", "For the two filters below.", scan, &ScanSettings::a));
    items.push_back(value_row("Value B", "The other end of Between.", scan, &ScanSettings::b));
    items.push_back(step_row(scan));
    filter("Equal to A", "Keeps the values that are A now.", re::Filter::Equal);
    filter("Between A and B", "Keeps the values from A to B.", re::Filter::Between);
    std::snprintf(text, sizeof(text), "Drops the scan (%zu KB of the car were read).", state.snapshot_bytes / 1024);
    items.push_back(button("Clear", text, {Kind::ScanClear}));
    return page;
}

Page candidates_page(const DebugState& state) {
    Page page{"Candidates", {}};
    for (const auto& c : state.candidates) {
        Item item = info(format_field_spec(c.spec), number(c.value), "Open it to freeze it or use it as a field.");
        item.page = kCandidate;
        item.spec = c.spec;
        page.items.push_back(std::move(item));
    }
    if (page.items.empty()) page.items.push_back(info("None left", "", "Start a new scan."));
    if (state.scan_count > state.candidates.size()) {
        char text[64];
        std::snprintf(text, sizeof(text), "%zu more", state.scan_count - state.candidates.size());
        page.items.push_back(info("Not shown", text, "Narrow the scan further."));
    }
    return page;
}

Page candidate_page(const FieldSpec& spec, const ScanSettings& scan, const DebugState& state) {
    const auto name = format_field_spec(spec);
    Page page{name, {}};
    auto& items = page.items;
    std::string value = "-";
    double now = 0.0;
    bool known = false;
    for (const auto& c : state.candidates)
        if (c.spec == spec) { now = c.value; known = true; value = number(now); break; }
    items.push_back(info("Live Value", value));
    if (const auto* f = frozen(state, spec)) {
        items.push_back(frozen_row("Frozen", *f, scan));
    } else {
        DevAction freeze{Kind::Freeze};
        freeze.spec = spec;
        freeze.a = now;
        items.push_back(button("Freeze", "Holds the value it has now. Then left and right change it.", freeze, known));
    }
    items.push_back(step_row(scan));
    for (int i = 0; i < mod::kFieldCount; ++i) {
        DevAction assign{Kind::AssignField};
        assign.field = static_cast<Field>(i);
        assign.spec = spec;
        Item item = button(std::string("Use as ") + kFieldLabels[i], "Saved to mt.ini at once.", assign);
        if (state.field_specs[i] == name) item.value = [](const Config&) { return std::string("In use"); };
        items.push_back(std::move(item));
    }
    return page;
}

Page frozen_page(const ScanSettings& scan, const DebugState& state) {
    Page page{"Frozen Values", {}};
    for (const auto& f : state.freezes) page.items.push_back(frozen_row(format_field_spec(f.spec), f, scan));
    if (page.items.empty()) page.items.push_back(info("Nothing frozen", "", "Freeze a candidate of the scanner to test it: a gear guess at 2, then drive."));
    else page.items.push_back(step_row(scan));
    return page;
}

Page diagnostics_page(const DebugState& state) {
    Page page{"Diagnostics", {}};
    auto& items = page.items;
    char text[64];
    for (const auto& warning : state.config_warnings) items.push_back(long_info("Warning", warning));
    items.push_back(info("Build", state.build_time, "When the running DLL was built. Changes after a hot reload."));
    std::snprintf(text, sizeof(text), "%s (%zu)", state.natives_ready ? "Ready" : "Not ready", state.handler_count);
    items.push_back(info("Natives", text));
    items.push_back(info("Vehicle Resolver", state.entity_ready ? "OK" : "Missing"));
    std::snprintf(text, sizeof(text), "%u", state.component_types);
    items.push_back(info("ECS Types", text));
    items.push_back(info("Vehicle", !state.in_vehicle ? "On foot" : state.is_driver ? "Driving" : "Passenger"));
    std::snprintf(text, sizeof(text), "0x%llX", static_cast<unsigned long long>(state.vehicle_object));
    items.push_back(info("Object", text));
    std::snprintf(text, sizeof(text), "%.1f m/s", state.speed);
    items.push_back(info("Speed", text));
    items.push_back(info("Drive Cut", state.drive_cut, "How neutral and the clutch stop the engine driving the wheels."));
    items.push_back(long_info("Engine", state.engine));
    return page;
}

} // namespace

Page dev_page(const Place& place, const ScanSettings& scan, const DebugState& state) {
    switch (place.page) {
    case kAutomap: return automap_page(state);
    case kFields: return fields_page(state);
    case kField: return field_page(state, place.field);
    case kScanner: return scanner_page(scan, state);
    case kCandidates: return candidates_page(state);
    case kCandidate: return candidate_page(place.spec, scan, state);
    case kFrozen: return frozen_page(scan, state);
    case kDiagnostics: return diagnostics_page(state);
    default: return developer_page(state);
    }
}

} // namespace menu
