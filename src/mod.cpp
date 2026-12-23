#include "mod.hpp"

#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/drivetrain.hpp"
#include "game/entity.hpp"
#include "game/natives.hpp"
#include "game/pad_hook.hpp"
#include "trans/pedals.hpp"
#include "hud/overlay.hpp"
#include "input/input.hpp"
#include "trans/gearbox.hpp"

#include <Windows.h>

#include <algorithm>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <sstream>

namespace mod {
namespace {

using natives::Guid;
using natives::invoke;

constexpr std::size_t kCandidatePreview = 200;
constexpr float kScanRefreshSeconds = 0.25f;
constexpr float kAutomapSampleSeconds = 1.0f / 30.0f;
constexpr float kAutomapResultSeconds = 0.5f;

// --- state owned by the game thread (tick) ---
Config g_config;
trans::Gearbox g_gearbox;
input::Poller g_poller;
re::Scanner g_scanner;
re::Snapshot g_last_snapshot;
std::vector<FreezeView> g_freezes;
bool g_manual_enabled{};
Guid g_vehicle{};
std::uintptr_t g_vehicle_object{};
bool g_engine_held_off{};   // we turned the engine off with auto-start disabled
bool g_power_cut{};         // the power multiplier is below 1 because of us
bool g_handbrake_on{};      // we are holding the car with SET_VEHICLE_HANDBRAKE
std::uintptr_t g_image_base{};
int g_last_forward_gear{1};
LARGE_INTEGER g_last_tick{};
float g_scan_refresh{};
std::string g_message;
float g_message_age{99.0f};
std::vector<std::string> g_warnings;
re::Automapper g_automap;
re::AutomapResult g_automap_result;
float g_automap_time{};
float g_automap_sample_timer{};
float g_automap_result_timer{};

// --- shared with the overlay thread ---
std::mutex g_publish_mutex;
HudState g_hud;
DebugState g_debug;
std::mutex g_command_mutex;
std::vector<std::function<void()>> g_commands;
std::mutex g_config_mutex; // guards the copy handed to the overlay
Config g_config_shared;

std::filesystem::path config_path() { return mtlog::data_directory() / L"mt.ini"; }

void save_config() {
    std::ofstream out(config_path(), std::ios::binary | std::ios::trunc);
    out << serialize_config(g_config);
    std::lock_guard lock(g_config_mutex);
    g_config_shared = g_config;
}

void load_config() {
    g_warnings.clear();
    std::ifstream in(config_path(), std::ios::binary);
    if (!in) {
        g_config = default_config();
        save_config();
        mtlog::writef("Wrote default settings to %s.", config_path().string().c_str());
    } else {
        std::stringstream text;
        text << in.rdbuf();
        g_config = parse_config(text.str(), &g_warnings);
        for (const auto& warning : g_warnings) mtlog::write(warning);
    }
    g_gearbox.set_config(g_config.gearbox);
    std::lock_guard lock(g_config_mutex);
    g_config_shared = g_config;
}

void notify(std::string text) {
    g_message = std::move(text);
    g_message_age = 0.0f;
}

std::optional<FieldSpec>& layout_field(Field field) {
    auto& d = g_config.drivetrain;
    switch (field) {
    case Field::Gear: return d.gear;
    case Field::NextGear: return d.next_gear;
    case Field::Rpm: return d.rpm;
    case Field::Clutch: return d.clutch;
    case Field::TopGear: return d.top_gear;
    case Field::Throttle: return d.throttle;
    }
    return d.gear;
}

void queue(std::function<void()> command) {
    std::lock_guard lock(g_command_mutex);
    if (g_commands.size() < 64) g_commands.push_back(std::move(command));
}

void run_commands() {
    std::vector<std::function<void()>> commands;
    {
        std::lock_guard lock(g_command_mutex);
        commands.swap(g_commands);
    }
    for (auto& command : commands) command();
}

void set_engine(Guid vehicle, bool on, bool instantly, bool disable_auto_start) {
    invoke<void>(g_config.natives.set_engine_on, vehicle, on, instantly, disable_auto_start);
}

void restore_power();
void release_handbrake();

// Hands the car back to the game: engine allowed to auto-start again, nothing frozen.
void release_vehicle() {
    restore_power();
    release_handbrake();
    if (g_vehicle.valid() && g_engine_held_off && invoke<bool>(g_config.natives.entity_exists, g_vehicle)) {
        set_engine(g_vehicle, false, true, false);
    }
    g_engine_held_off = false;
}

float tick_seconds() {
    LARGE_INTEGER now{}, frequency{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    const float dt = g_last_tick.QuadPart
        ? static_cast<float>(now.QuadPart - g_last_tick.QuadPart) / static_cast<float>(frequency.QuadPart)
        : 0.0f;
    g_last_tick = now;
    return std::clamp(dt, 0.0f, 0.25f);
}

DriveCut effective_drive_cut() {
    const auto& d = g_config.drivetrain;
    switch (d.drive_cut) {
    case DriveCut::Auto:
        if (d.clutch) return DriveCut::Clutch;
        if (pad_hook::installed()) return DriveCut::Input;
        if (d.throttle) return DriveCut::Throttle;
        return natives::find(g_config.natives.power_multiplier) ? DriveCut::Power : DriveCut::None;
    case DriveCut::Input: return pad_hook::installed() ? DriveCut::Input : DriveCut::None;
    case DriveCut::Clutch: return d.clutch ? DriveCut::Clutch : DriveCut::None;
    case DriveCut::Throttle: return d.throttle ? DriveCut::Throttle : DriveCut::None;
    case DriveCut::Power: return natives::find(g_config.natives.power_multiplier) ? DriveCut::Power : DriveCut::None;
    case DriveCut::None: return DriveCut::None;
    }
    return DriveCut::None;
}

void release_handbrake() {
    if (g_handbrake_on && g_vehicle.valid() && invoke<bool>(g_config.natives.entity_exists, g_vehicle))
        invoke<void>(g_config.natives.set_handbrake, g_vehicle, false);
    g_handbrake_on = false;
}

std::uint16_t pad_buttons(const std::vector<keys::Binding>& bindings) {
    std::uint16_t mask{};
    for (const auto& b : bindings) if (b.kind == keys::Kind::PadButton) mask |= b.code;
    return mask;
}

bool binds(const std::vector<keys::Binding>& bindings, keys::Kind kind) {
    for (const auto& b : bindings) if (b.kind == kind) return true;
    return false;
}

// Hands the pedals to the manual gearbox (or back to the game when `out` is null).
void route_input(const trans::GearboxOutput* out, float speed) {
    if (!out) {
        pad_hook::set_routing(false, {}, 0, false, false);
        release_handbrake();
        return;
    }
    const auto& b = g_config.bindings;
    trans::PedalContext context;
    context.gear = out->gear;
    // Only the Input method scales the throttle; others cut drive their own way.
    context.engagement = effective_drive_cut() == DriveCut::Input ? out->engagement : 1.0f;
    context.stalled = !out->engine_on;
    context.speed = speed;
    const std::uint16_t hidden = pad_buttons(b.shift_up) | pad_buttons(b.shift_down) | pad_buttons(b.neutral) |
        pad_buttons(b.clutch) | pad_buttons(b.engine_start);
    pad_hook::set_routing(true, context, hidden, binds(b.clutch, keys::Kind::PadLeftTrigger),
        binds(b.clutch, keys::Kind::PadRightTrigger));
    const bool want = pad_hook::wants_handbrake();
    if (want != g_handbrake_on) {
        invoke<void>(g_config.natives.set_handbrake, g_vehicle, want);
        g_handbrake_on = want;
    }
}

void restore_power() {
    if (g_power_cut && g_vehicle.valid() && invoke<bool>(g_config.natives.entity_exists, g_vehicle))
        invoke<void>(g_config.natives.power_multiplier, g_vehicle, 1.0f);
    g_power_cut = false;
}

// Neutral or a pressed clutch must stop the engine driving the wheels.
void apply_drive_cut(float engagement) {
    const auto& d = g_config.drivetrain;
    const auto mode = effective_drive_cut();
    if (mode != DriveCut::Power) restore_power();
    switch (mode) {
    case DriveCut::Clutch:
        drivetrain::write(g_vehicle_object, *d.clutch, d.clutch_inverted ? 1.0 - engagement : engagement);
        break;
    case DriveCut::Throttle:
        if (engagement < 0.999f) {
            // Negative values are braking in GTA 6: leave those alone.
            if (const auto throttle = drivetrain::read(g_vehicle_object, *d.throttle); throttle && *throttle > 0.0)
                drivetrain::write(g_vehicle_object, *d.throttle, *throttle * engagement);
        }
        break;
    case DriveCut::Power:
        if (engagement < 0.999f) {
            invoke<void>(g_config.natives.power_multiplier, g_vehicle, std::max(0.0f, engagement));
            g_power_cut = true;
        } else {
            restore_power();
        }
        break;
    default: break;
    }
}

void apply_gearbox_output(const trans::GearboxOutput& out) {
    const auto& d = g_config.drivetrain;
    if (out.gear > 0) g_last_forward_gear = out.gear;
    // Neutral keeps a forward gear selected with the clutch open, as manual mods for RAGE do.
    const int game_gear = out.gear == trans::kReverse ? d.reverse_gear_value
        : out.gear == trans::kNeutral ? g_last_forward_gear : out.gear;
    // Writing both current and next gear each frame stops the automatic box from shifting.
    if (d.gear) drivetrain::write(g_vehicle_object, *d.gear, game_gear);
    for (const auto& copy : d.gear_copies) drivetrain::write(g_vehicle_object, copy, game_gear);
    if (d.next_gear) drivetrain::write(g_vehicle_object, *d.next_gear, game_gear);
    apply_drive_cut(out.engagement);

    switch (out.event) {
    case trans::Event::Stalled:
        set_engine(g_vehicle, false, true, true);
        g_engine_held_off = true;
        notify("STALLED  -  clutch in + start");
        mtlog::write("Engine stalled.");
        break;
    case trans::Event::Started:
        set_engine(g_vehicle, true, false, false);
        g_engine_held_off = false;
        notify("Engine started");
        break;
    case trans::Event::ShiftRefused: notify("Clutch!"); break;
    case trans::Event::StartRefused: notify("Clutch in or neutral to start"); break;
    default: break;
    }
}

void refresh_scan(float dt) {
    g_scan_refresh -= dt;
    if (!g_scanner.active() || g_scan_refresh > 0.0f || !overlay::panel_open()) return;
    g_scan_refresh = kScanRefreshSeconds;
    g_last_snapshot = drivetrain::snapshot(g_vehicle_object, g_config.game);
}

void publish(const trans::GearboxOutput* out, float speed, bool is_driver) {
    HudState hud;
    hud.manual_enabled = g_manual_enabled;
    hud.drivetrain_mapped = g_config.drivetrain.gear.has_value();
    hud.visible = g_config.hud.enabled && is_driver && g_vehicle_object && g_manual_enabled;
    hud.speed = speed;
    hud.message = g_message;
    hud.message_age = g_message_age;
    hud.drive_cut = drive_cut_name(effective_drive_cut());
    if (out) {
        hud.gear = out->gear;
        hud.rpm = out->rpm;
        hud.engagement = out->engagement;
        hud.stalled = !out->engine_on;
        hud.shift_light = out->shift_light;
    }

    DebugState debug;
    debug.natives_ready = natives::ready();
    debug.handler_count = natives::handler_count();
    debug.entity_ready = entity::ready();
    debug.component_types = entity::component_type_count();
    debug.in_vehicle = g_vehicle.valid();
    debug.is_driver = is_driver;
    debug.vehicle_object = g_vehicle_object;
    debug.speed = speed;
    debug.drive_cut = hud.drive_cut;
    for (int i = 0; i < kFieldCount; ++i) {
        const auto& spec = layout_field(static_cast<Field>(i));
        debug.field_specs[i] = spec ? format_field_spec(*spec) : std::string{};
        if (spec && g_vehicle_object) {
            if (const auto value = drivetrain::read(g_vehicle_object, *spec)) {
                debug.field_known[i] = true;
                debug.field_values[i] = *value;
            }
        }
    }
    debug.scan_active = g_scanner.active();
    debug.scan_type = g_scanner.type();
    debug.scan_count = g_scanner.count();
    for (const auto& region : g_last_snapshot) debug.snapshot_bytes += region.bytes.size();
    const auto& candidates = g_scanner.candidates();
    for (std::size_t i = 0; i < candidates.size() && i < kCandidatePreview; ++i) {
        CandidateView view{g_scanner.spec(candidates[i]), candidates[i].previous};
        g_scanner.read(g_last_snapshot, candidates[i], view.value);
        debug.candidates.push_back(view);
    }
    debug.freezes = g_freezes;
    debug.config_warnings = g_warnings;
    debug.automap_active = g_automap.active();
    debug.automap = g_automap_result;

    std::lock_guard lock(g_publish_mutex);
    g_hud = std::move(hud);
    g_debug = std::move(debug);
}

void tick() {
    const float dt = tick_seconds();
    g_message_age += dt;
    run_commands();

    auto frame = g_poller.poll(g_config, dt);
    const float raw_throttle = frame.driver.throttle; // the auto-mapper needs it even with the panel open
    if (overlay::panel_open() && g_config.panel_takes_focus) frame.driver = {}; // the panel has the keyboard
    if (frame.toggle_mod) {
        g_manual_enabled = !g_manual_enabled;
        if (!g_manual_enabled) {
            restore_power();
            route_input(nullptr, 0.0f);
            if (g_engine_held_off) set_engine(g_vehicle, true, false, false);
            g_engine_held_off = false;
        } else {
            g_gearbox.reset(true);
        }
        notify(g_manual_enabled ? "Manual transmission ON" : "Manual transmission OFF");
        mtlog::write(g_manual_enabled ? "Manual mode enabled." : "Manual mode disabled.");
    }

    if (!pad_hook::installed())
        pad_hook::install(g_image_base, g_config.game.gameinput_getter_rva, g_config.game.gameinput_global_rva);

    const auto& n = g_config.natives;
    const Guid ped = invoke<Guid>(n.player_ped, std::int32_t{0});
    Guid vehicle{};
    if (ped.valid() && invoke<bool>(n.entity_exists, ped)) vehicle = invoke<Guid>(n.vehicle_ped_is_in, ped, false);
    // GET_PED_IN_VEHICLE_SEAT is only "likely" identified for this build, and GTA 6 may number
    // the driver's seat differently, so accept seat -1 or 0. (Only whole GUIDs are compared:
    // the low half is shared by every entity.) In Scarlett 1.0.2.1 under VODKA it returns
    // nothing for any seat, so when both are empty the native is unusable: assume the driver.
    bool is_driver = false;
    Guid seat_driver{}, seat_zero{};
    if (vehicle.valid()) {
        seat_driver = invoke<Guid>(n.ped_in_vehicle_seat, vehicle, std::int32_t{-1});
        seat_zero = invoke<Guid>(n.ped_in_vehicle_seat, vehicle, std::int32_t{0});
        auto same = [&](const Guid& g) { return g.valid() && g == ped; };
        is_driver = same(seat_driver) || same(seat_zero) || (!seat_driver.valid() && !seat_zero.valid());
    }

    if (!(vehicle == g_vehicle)) {
        if (vehicle.valid()) {
            mtlog::writef("Entered vehicle %016llX:%016llX. Player %016llX:%016llX, seat -1 %016llX:%016llX, "
                          "seat 0 %016llX:%016llX -> driver: %s",
                vehicle.high, vehicle.low, ped.high, ped.low, seat_driver.high, seat_driver.low,
                seat_zero.high, seat_zero.low, is_driver ? "yes" : "no");
        }
        release_vehicle();
        g_vehicle = vehicle;
        g_scanner.clear();
        g_last_snapshot.clear();
        g_freezes.clear();
        g_gearbox.reset(true);
        g_last_forward_gear = 1;
        if (g_automap.active()) {
            g_automap.stop();
            g_automap_result = {};
            notify("Auto-map stopped: vehicle changed");
        }
    }
    g_vehicle_object = vehicle.valid() ? entity::resolve_vehicle(vehicle) : 0;

    const float speed = g_vehicle_object ? invoke<float>(n.entity_speed, vehicle) : 0.0f;
    std::optional<trans::GearboxOutput> out;
    const auto& d = g_config.drivetrain;
    // Until the gear field is mapped the game's automatic box is in charge, so the gearbox
    // (and its stalling) stays off; the HUD tells the player to map it with F8.
    // While auto-mapping the game's automatic box must shift on its own, so the gearbox is off.
    if (is_driver && g_vehicle_object && g_manual_enabled && d.gear && !g_automap.active()) {
        trans::VehicleSnapshot state;
        state.speed = speed;
        if (d.rpm) {
            if (const auto rpm = drivetrain::read(g_vehicle_object, *d.rpm))
                state.game_rpm = static_cast<float>(*rpm) * d.rpm_scale;
        }
        if (d.top_gear) {
            if (const auto top = drivetrain::read(g_vehicle_object, *d.top_gear)) state.game_top_gear = static_cast<int>(*top);
        }
        out = g_gearbox.update(dt, frame.driver, state);
        apply_gearbox_output(*out);
    }
    route_input(out ? &*out : nullptr, speed);
    if (g_vehicle_object) {
        for (const auto& f : g_freezes) drivetrain::write(g_vehicle_object, f.spec, f.value);
        refresh_scan(dt);
    }
    // Recording needs only the car: a passenger seat still shows the box shifting.
    if (g_automap.active() && g_vehicle_object) {
        g_automap_time += dt;
        g_automap_sample_timer -= dt;
        g_automap_result_timer -= dt;
        if (g_automap_sample_timer <= 0.0f) {
            g_automap_sample_timer = kAutomapSampleSeconds;
            g_automap.sample(drivetrain::snapshot(g_vehicle_object, g_config.game), g_automap_time, speed, raw_throttle);
        }
        if (g_automap_result_timer <= 0.0f) {
            g_automap_result_timer = kAutomapResultSeconds;
            g_automap_result = g_automap.result();
        }
    }
    publish(out ? &*out : nullptr, speed, is_driver);
}

} // namespace

const char* field_name(Field field) {
    switch (field) {
    case Field::Gear: return "gear";
    case Field::NextGear: return "next_gear";
    case Field::Rpm: return "rpm";
    case Field::Clutch: return "clutch";
    case Field::TopGear: return "top_gear";
    case Field::Throttle: return "throttle";
    }
    return "?";
}

bool start() {
    mtlog::write("---- GTA 6 Manual Transmission starting ----");
    load_config();
    g_manual_enabled = g_config.enabled_on_start;

    const auto image = memory::find_game_image(g_config.game.image_timestamp, g_config.game.image_size);
    if (!image.base || !image.text_start) {
        mtlog::writef("Game image (timestamp 0x%08X, size 0x%08X) not found. Unsupported build, or injected "
                      "into the launcher instead of vodka.exe.", g_config.game.image_timestamp, g_config.game.image_size);
        return false;
    }
    mtlog::writef("Game image at 0x%llX.", static_cast<unsigned long long>(image.base));
    g_image_base = image.base;
    if (!entity::initialize(image, g_config.game)) mtlog::write("Vehicle resolver unavailable; the mod will stay idle.");
    if (!overlay::start()) mtlog::write("Overlay failed to start; continuing without HUD.");
    if (!natives::initialize(image, &tick)) {
        overlay::stop();
        return false;
    }
    mtlog::write("Ready. F9 toggles manual mode, F8 opens the setup panel.");
    return true;
}

bool stop() {
    // Give the car back before unhooking: the next tick runs this, then we wait for it.
    queue([] {
        restore_power();
        route_input(nullptr, 0.0f);
        if (g_engine_held_off) set_engine(g_vehicle, true, false, false);
        g_engine_held_off = false;
        g_freezes.clear();
    });
    Sleep(200);
    if (!pad_hook::uninstall()) mtlog::write("Pad hook: a call may still be in flight.");
    if (!natives::shutdown()) return false;
    overlay::stop();
    mtlog::write("---- stopped ----");
    return true;
}

HudState hud_state() {
    std::lock_guard lock(g_publish_mutex);
    return g_hud;
}

DebugState debug_state() {
    std::lock_guard lock(g_publish_mutex);
    return g_debug;
}

Config config_copy() {
    std::lock_guard lock(g_config_mutex);
    return g_config_shared;
}

void scan_start(ValueType type) {
    queue([type] {
        g_last_snapshot = drivetrain::snapshot(g_vehicle_object, g_config.game);
        g_scanner.start(g_last_snapshot, type);
        mtlog::writef("New %s scan: %zu candidates.", value_type_name(type), g_scanner.count());
    });
}

void scan_filter(re::Filter filter, double a, double b) {
    queue([filter, a, b] {
        g_last_snapshot = drivetrain::snapshot(g_vehicle_object, g_config.game);
        g_scanner.apply(g_last_snapshot, filter, a, b);
    });
}

void scan_clear() {
    queue([] { g_scanner.clear(); g_last_snapshot.clear(); });
}

void freeze(const FieldSpec& spec, double value) {
    queue([spec, value] {
        for (auto& f : g_freezes) if (f.spec == spec) { f.value = value; return; }
        g_freezes.push_back({spec, value});
    });
}

void unfreeze(std::size_t index) {
    queue([index] { if (index < g_freezes.size()) g_freezes.erase(g_freezes.begin() + static_cast<std::ptrdiff_t>(index)); });
}

void write_once(const FieldSpec& spec, double value) {
    queue([spec, value] { drivetrain::write(g_vehicle_object, spec, value); });
}

void assign_field(Field field, const FieldSpec& spec) {
    queue([field, spec] {
        layout_field(field) = spec;
        save_config();
        mtlog::writef("drivetrain.%s = %s (saved).", field_name(field), format_field_spec(spec).c_str());
    });
}

void clear_field(Field field) {
    queue([field] { layout_field(field).reset(); save_config(); });
}

void automap_start() {
    queue([] {
        if (!g_vehicle_object) { notify("Get in a car first"); return; }
        restore_power();
        route_input(nullptr, 0.0f);
        g_automap.start(drivetrain::snapshot(g_vehicle_object, g_config.game));
        g_automap_result = g_automap.result();
        g_automap_time = g_automap_sample_timer = g_automap_result_timer = 0.0f;
        notify("Auto-map: idle a moment, then drive through the gears");
        mtlog::writef("Auto-map started: %zu gear, %zu rpm, %zu clutch candidates.",
            g_automap_result.progress.gear_candidates, g_automap_result.progress.rpm_candidates,
            g_automap_result.progress.clutch_candidates);
    });
}

void automap_stop() {
    queue([] { g_automap.stop(); g_automap_result = {}; });
}

void automap_apply() {
    queue([] {
        const auto r = g_automap.result();
        if (!r.gear) { notify("Auto-map: no gear found yet"); return; }
        auto& d = g_config.drivetrain;
        d.gear = r.gear->spec;
        d.next_gear = r.next_gear ? std::optional<FieldSpec>(r.next_gear->spec) : std::nullopt;
        d.gear_copies = r.gear_copies;
        if (r.rpm) d.rpm = r.rpm->spec;
        if (r.clutch && !(d.rpm && *d.rpm == r.clutch->spec) && !(r.throttle && r.throttle->spec == r.clutch->spec)) {
            d.clutch = r.clutch->spec;
            d.clutch_inverted = r.clutch_inverted;
        } else if (r.clutch) {
            mtlog::writef("Auto-map: ignored clutch %s, it is the rpm/throttle field.", format_field_spec(r.clutch->spec).c_str());
        }
        if (r.throttle) d.throttle = r.throttle->spec;
        save_config();
        mtlog::writef("Auto-map: clutch=%s%s throttle=%s (score %.2f). Drive cut: %s.",
            r.clutch ? format_field_spec(r.clutch->spec).c_str() : "-", r.clutch_inverted ? " (inverted)" : "",
            r.throttle ? format_field_spec(r.throttle->spec).c_str() : "-", r.throttle ? r.throttle->score : 0.0f,
            drive_cut_name(effective_drive_cut()));
        mtlog::write("Changing floats next to the gear (spec min max mean dips/near-shift rises/near-shift):");
        for (const auto& s : g_automap.summarize_region(r.next_gear ? r.next_gear->spec : r.gear->spec)) {
            mtlog::writef("  %-14s %8.3f %8.3f %8.3f  %3d/%-3d %3d/%-3d", format_field_spec(s.spec).c_str(),
                s.min, s.max, s.mean, s.dips, s.dips_near_shift, s.rises, s.rises_near_shift);
        }
        mtlog::writef("Auto-map applied after %.0f s: gear=%s (score %.2f, %d changes, top seen %d) next_gear=%s "
                      "copies=[%s] rpm=%s clutch=%s",
            r.progress.seconds, format_field_spec(r.gear->spec).c_str(), r.gear->score, r.gear->changes,
            r.highest_gear_seen, r.next_gear ? format_field_spec(r.next_gear->spec).c_str() : "-",
            format_field_list(r.gear_copies).c_str(), r.rpm ? format_field_spec(r.rpm->spec).c_str() : "-",
            r.clutch ? format_field_spec(r.clutch->spec).c_str() : "-");
        g_automap.stop();
        g_automap_result = {};
        g_gearbox.reset(true);
        notify(g_manual_enabled ? "Mapped! Manual transmission is live" : "Mapped! Press F9 for manual");
    });
}

void reload_config() {
    queue([] { load_config(); notify("Settings reloaded"); mtlog::write("Settings reloaded."); });
}

} // namespace mod
