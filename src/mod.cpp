#include "mod.hpp"

#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/drivetrain.hpp"
#include "game/entity.hpp"
#include "game/natives.hpp"
#include "game/pad_hook.hpp"
#include "game/physics_hook.hpp"
#include "trans/clutch.hpp"
#include "trans/drive_input.hpp"
#include "trans/pedals.hpp"
#include "hud/overlay.hpp"
#include "input/input.hpp"
#include "re/probe.hpp"
#include "trans/gearbox.hpp"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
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
constexpr float kRollingAgainst = 0.2f; // m/s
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
bool g_stopping{};          // the car was handed back for unloading: do nothing more
Guid g_vehicle{};
std::uintptr_t g_vehicle_object{};
bool g_engine_held_off{};   // we turned the engine off with auto-start disabled
bool g_power_cut{};         // the power multiplier is below 1 because of us
bool g_engine_logged{};     // the clutch hook was reported for this car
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

// Diagnostics: the engine test and the driving recorder share one CSV writer.
re::Probe g_probe;
bool g_probe_running{};
float g_last_engagement{1.0f};
bool g_burnout_on{};        // SET_VEHICLE_BURNOUT is on because of us
std::ofstream g_csv;
float g_csv_time{};
float g_record_left{};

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
void stop_tests(const char* reason);

// Hands the car back to the game: engine allowed to auto-start again, nothing frozen.
void release_vehicle() {
    stop_tests("vehicle changed");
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
        if (physics_hook::engine().live) return DriveCut::Physics;
        if (d.clutch) return DriveCut::Clutch;
        if (pad_hook::installed()) return DriveCut::Input;
        if (d.throttle) return DriveCut::Throttle;
        return natives::find(g_config.natives.power_multiplier) ? DriveCut::Power : DriveCut::None;
    case DriveCut::Physics: return physics_hook::engine().live ? DriveCut::Physics : DriveCut::None;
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

// A stalled engine in gear holds a standing car, as its compression would.
bool rolls_freely(const trans::GearboxOutput& out, float speed) {
    return g_config.rollback && (out.engine_on || out.engagement < 0.5f || speed > trans::kStandstillSpeed);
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
    const auto cut = effective_drive_cut();
    context.engagement = cut == DriveCut::Input ? out->engagement : 1.0f;
    context.forward = invoke<natives::Vec3>(g_config.natives.speed_vector, g_vehicle, true).y;
    context.allow_burnout = g_config.burnout && cut == DriveCut::Physics && out->engagement > 0.5f;
    context.free_engine = cut == DriveCut::Physics && out->engagement < 0.05f;
    context.free_roll = cut == DriveCut::Physics && physics_hook::drive_input_installed() && rolls_freely(*out, speed);
    context.stalled = !out->engine_on;
    context.speed = speed;
    const std::uint16_t hidden = pad_buttons(b.shift_up) | pad_buttons(b.shift_down) | pad_buttons(b.neutral) |
        pad_buttons(b.clutch) | pad_buttons(b.engine_start);
    pad_hook::set_routing(true, context, hidden, binds(b.clutch, keys::Kind::PadLeftTrigger),
        binds(b.clutch, keys::Kind::PadRightTrigger));
    // Rolling the wrong way, the simulated brake slows the car smoothly; the handbrake only holds it.
    const bool want = pad_hook::wants_handbrake() &&
        !(cut == DriveCut::Physics && physics_hook::drive_input_installed() && speed > trans::kStandstillSpeed);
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
    case trans::Event::TooFastForReverse: notify("Too fast for R: brake first"); break;
    case trans::Event::StartRefused: notify("Clutch in or neutral to start"); break;
    default: break;
    }
}

// ---------- engine test and recorder ----------

// Drivetrain floats next to the gear in Scarlett 1.0.2.1. 0x70 looks like the clutch, and
// 0x64/0x68 like the RPM and its copy: the engine test decides.
constexpr std::uint32_t kDrivetrainComponent = 16;
constexpr std::uint32_t kFirstFloat = 0x60, kLastFloat = 0xD4;

FieldSpec drivetrain_float(std::uint32_t offset) {
    return {false, kDrivetrainComponent, offset, ValueType::F32};
}

bool open_csv(const wchar_t* name) {
    g_csv.close();
    g_csv.clear();
    g_csv.open(mtlog::data_directory() / name, std::ios::trunc);
    g_csv_time = 0.0f;
    if (!g_csv) { notify("Could not write the test file"); return false; }
    g_csv << "t,phase,manual,mod_gear,engagement,pad,rt,lt,game_gear,next_gear,speed,"
             "rel_x,rel_y,rel_z,vel_x,vel_y,vel_z,fwd_x,fwd_y,fwd_z,in_air,throttle_field,"
             "engine_live,engine_rpm,idle_rpm,max_rpm,clutch_used,clutch_game,clutch_type,steps,wheel_rpm,ratio,cur_gear,tgt_gear,gears,reverse_i,first_i,handbrake,brake,"
             "i10,i14,i18,i1C,i20,i24,i28,i2C,i30,i34,i38,i3C,engine_throttle,engine_torque";
    char text[16];
    for (auto offset = kFirstFloat; offset <= kLastFloat; offset += 4) {
        std::snprintf(text, sizeof(text), ",f%02X", offset);
        g_csv << text;
    }
    for (int i = 0; i < physics_hook::kWheels; ++i)
        for (const char* value : {"driven", "speed", "radius", "brake", "handbrake"}) g_csv << ",w" << i << '_' << value;
    g_csv << ",drive_torque,drive_inertia,drive_limit,simulated,died,player_throttle";
    g_csv << '\n';
    return true;
}

// One row per frame, read before the mod writes anything: a field we wrote last frame that
// still holds our value was not overwritten by the game.
void write_csv_row(float dt, float speed) {
    if (!g_csv.is_open() || !g_vehicle_object) return;
    g_csv_time += dt;
    const auto& n = g_config.natives;
    const auto& d = g_config.drivetrain;
    const auto pad = pad_hook::latest();
    const auto relative = invoke<natives::Vec3>(n.speed_vector, g_vehicle, true);
    const auto velocity = invoke<natives::Vec3>(n.speed_vector, g_vehicle, false);
    const auto forward = invoke<natives::Vec3>(n.forward_vector, g_vehicle);
    auto field = [](const std::optional<FieldSpec>& spec) {
        return spec ? drivetrain::read(g_vehicle_object, *spec).value_or(-99.0) : -99.0;
    };
    auto vec = [](const natives::Vec3& v) { g_csv << ',' << v.x << ',' << v.y << ',' << v.z; };
    g_csv << g_csv_time << ',' << (g_probe_running ? re::probe_phase_name(g_probe.phase()) : "drive") << ','
          << g_manual_enabled << ',' << g_gearbox.gear() << ',' << g_last_engagement << ',' << pad.present << ','
          << pad.right_trigger << ',' << pad.left_trigger << ',' << field(d.gear) << ',' << field(d.next_gear) << ','
          << speed;
    vec(relative);
    vec(velocity);
    vec(forward);
    g_csv << ',' << invoke<bool>(n.in_air, g_vehicle) << ',' << field(d.throttle);
    const auto e = physics_hook::engine();
    g_csv << ',' << e.live << ',' << e.rpm << ',' << e.idle_rpm << ',' << e.max_rpm << ',' << e.clutch << ','
          << e.game_clutch << ',' << e.clutch_type << ',' << e.steps << ',' << e.wheel_rpm;
    // The gearbox's own fields: ratio, current and target gear, gear count, reverse and neutral index.
    g_csv << ',' << drivetrain::read(g_vehicle_object, drivetrain_float(0x94)).value_or(-99.0);
    for (const std::uint32_t offset : {0xD4u, 0xDCu, 0xE4u, 0xF4u, 0xF8u})
        g_csv << ',' << drivetrain::read(g_vehicle_object, {false, kDrivetrainComponent, offset, ValueType::I32}).value_or(-99.0);
    g_csv << ',' << g_handbrake_on << ',' << e.brake;
    for (const float input : e.inputs) g_csv << ',' << input;
    g_csv << ',' << e.throttle << ',' << e.torque;
    for (auto offset = kFirstFloat; offset <= kLastFloat; offset += 4)
        g_csv << ',' << drivetrain::read(g_vehicle_object, drivetrain_float(offset)).value_or(-99.0);
    for (const auto& w : e.wheels)
        g_csv << ',' << w.driven << ',' << w.speed << ',' << w.radius << ',' << w.brake << ',' << w.handbrake;
    for (const float value : e.drive) g_csv << ',' << value;
    g_csv << ',' << e.simulated << ',' << e.died << ',' << pad_hook::player_throttle();
    g_csv << '\n';
}

void set_burnout(bool on) {
    if (on == g_burnout_on) return;
    if (g_vehicle.valid() && invoke<bool>(g_config.natives.entity_exists, g_vehicle))
        invoke<void>(g_config.natives.set_burnout, g_vehicle, on);
    g_burnout_on = on;
}

// Ends a test or recording and undoes everything it applied. `reason` is null when it finished.
void stop_tests(const char* reason) {
    if (!g_probe_running && !g_csv.is_open()) return;
    const bool was_probe = g_probe_running;
    if (was_probe) {
        g_probe.abort();
        g_probe_running = false;
        pad_hook::set_override(false, 0.0f);
        set_burnout(false);
        restore_power();
        release_handbrake();
        g_gearbox.reset(true);
    }
    g_csv.close();
    g_record_left = 0.0f;
    const char* what = was_probe ? "Engine test" : "Recording";
    notify(std::string(what) + (reason ? " stopped: " : " finished") + (reason ? reason : ""));
    mtlog::writef("%s %s%s. Data: %s", what, reason ? "stopped: " : "finished", reason ? reason : "",
        (mtlog::data_directory() / (was_probe ? L"clutch-test.csv" : L"telemetry.csv")).string().c_str());
}

void run_probe(float dt, float speed) {
    const auto& n = g_config.natives;
    const auto previous = g_probe.phase();
    const auto actions = g_probe.update(dt, speed);
    if (g_probe.phase() != previous)
        mtlog::writef("Engine test: %s -> %s at %.1f m/s.", re::probe_phase_name(previous),
            re::probe_phase_name(g_probe.phase()), speed);
    if (!g_probe.active()) {
        stop_tests(g_probe.phase() == re::ProbePhase::Aborted ? "the car would not stop" : nullptr);
        return;
    }
    pad_hook::set_override(actions.override_pedals, actions.throttle);
    if (actions.handbrake != g_handbrake_on) {
        invoke<void>(n.set_handbrake, g_vehicle, actions.handbrake);
        g_handbrake_on = actions.handbrake;
    }
    if (actions.write_clutch) drivetrain::write(g_vehicle_object, drivetrain_float(0x70), 0.0);
    if (actions.write_rpm) {
        drivetrain::write(g_vehicle_object, drivetrain_float(0x64), re::kProbeRpm);
        drivetrain::write(g_vehicle_object, drivetrain_float(0x68), re::kProbeRpm);
    }
    if (actions.power_zero) {
        invoke<void>(n.power_multiplier, g_vehicle, 0.0f);
        g_power_cut = true;
    } else {
        restore_power();
    }
    if (actions.nudge_back) {
        const auto f = invoke<natives::Vec3>(n.forward_vector, g_vehicle);
        const auto v = invoke<natives::Vec3>(n.speed_vector, g_vehicle, false);
        const float length = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
        if (length > 0.9f && length < 1.1f) // otherwise it is not the forward vector: do not push
            invoke<void>(n.set_velocity, g_vehicle,
                natives::Vec3{-f.x * re::kProbeBackSpeed, -f.y * re::kProbeBackSpeed, v.z, 0.0f});
    }
    set_burnout(actions.burnout);
}

std::string engine_status(const physics_hook::Engine& engine) {
    if (!physics_hook::installed()) return "clutch hook not installed (see mt.log)";
    if (!engine.live) return "clutch hook installed, waiting (drive with manual mode on)";
    char text[128];
    std::snprintf(text, sizeof(text), "%.0f rpm (idle %.0f, max %.0f), clutch %.2f, game's clutch %.2f, type %d",
        engine.rpm, engine.idle_rpm, engine.max_rpm, engine.clutch, engine.game_clutch, engine.clutch_type);
    return text;
}

std::string test_status() {
    char text[96]{};
    if (g_probe_running)
        std::snprintf(text, sizeof(text), "Engine test: %s. Hands off.", re::probe_phase_name(g_probe.phase()));
    else if (g_csv.is_open())
        std::snprintf(text, sizeof(text), "Recording: %.0f s left. Drive and shift.", g_record_left);
    return text;
}

void refresh_scan(float dt) {
    g_scan_refresh -= dt;
    if (!g_scanner.active() || g_scan_refresh > 0.0f || !overlay::panel_open()) return;
    g_scan_refresh = kScanRefreshSeconds;
    g_last_snapshot = drivetrain::snapshot(g_vehicle_object, g_config.game);
}

void publish(const trans::GearboxOutput* out, float speed, bool is_driver) {
    const auto engine = physics_hook::engine();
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
        if (engine.live) hud.engine_rpm = engine.rpm;
        if (engine.live) hud.max_rpm = engine.max_rpm;
        if (engine.live && engine.max_rpm > 0.0f && out->gear != trans::kNeutral && out->engagement < 0.95f && speed > 2.0f)
            hud.match_rpm = engine.wheel_rpm / engine.max_rpm;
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
    debug.engine = engine_status(engine);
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
    debug.test_status = test_status();

    std::lock_guard lock(g_publish_mutex);
    g_hud = std::move(hud);
    g_debug = std::move(debug);
}

void tick() {
    const float dt = tick_seconds();
    g_message_age += dt;
    run_commands();
    if (g_stopping) return; // or this tick would hook the pad again behind stop()'s back

    auto frame = g_poller.poll(g_config, dt);
    const float raw_throttle = frame.driver.throttle; // the auto-mapper needs it even with the panel open
    if (overlay::panel_open() && g_config.panel_takes_focus) frame.driver = {}; // the panel has the keyboard
    if (frame.toggle_mod) {
        stop_tests("manual mode toggled");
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
        g_engine_logged = false;
        if (g_automap.active()) {
            g_automap.stop();
            g_automap_result = {};
            notify("Auto-map stopped: vehicle changed");
        }
    }
    g_vehicle_object = vehicle.valid() ? entity::resolve_vehicle(vehicle) : 0;

    const float speed = g_vehicle_object ? invoke<float>(n.entity_speed, vehicle) : 0.0f;
    write_csv_row(dt, speed);
    if (g_csv.is_open() && !g_probe_running) {
        g_record_left -= dt;
        if (g_record_left <= 0.0f) stop_tests(nullptr);
    }
    if (g_probe_running) {
        if (g_vehicle_object) run_probe(dt, speed);
        else stop_tests("no car");
    }
    std::optional<trans::GearboxOutput> out;
    const auto& d = g_config.drivetrain;
    // Until the gear field is mapped the game's automatic box is in charge, so the gearbox
    // (and its stalling) stays off; the HUD tells the player to map it with F8.
    // While auto-mapping the game's automatic box must shift on its own, so the gearbox is off.
    if (is_driver && g_vehicle_object && g_manual_enabled && d.gear && !g_automap.active() && !g_probe_running) {
        trans::VehicleSnapshot state;
        state.speed = speed;
        state.forward = invoke<natives::Vec3>(n.speed_vector, vehicle, true).y;
        const auto engine = physics_hook::engine();
        if (engine.live && engine.max_rpm > 0.0f) {
            state.game_rpm = engine.rpm / engine.max_rpm;
            if (!d.top_gear && engine.top_gear > 0) state.game_top_gear = engine.top_gear;
            state.wheel_rpm = engine.wheel_rpm / engine.max_rpm;
            state.engine_simulated = engine.simulated;
            state.engine_died = engine.died;
            if (!g_engine_logged) {
                g_engine_logged = true;
                mtlog::writef("Clutch hook is live on this car: %s.", engine_status(engine).c_str());
            }
        } else if (d.rpm) {
            if (const auto rpm = drivetrain::read(g_vehicle_object, *d.rpm))
                state.game_rpm = static_cast<float>(*rpm) * d.rpm_scale;
        }
        if (d.top_gear) {
            if (const auto top = drivetrain::read(g_vehicle_object, *d.top_gear)) state.game_top_gear = static_cast<int>(*top);
        }
        out = g_gearbox.update(dt, frame.driver, state);
        // The real engine speed holds with the clutch open too: no need to estimate it.
        if (engine.live && out->engine_on) {
            out->rpm = std::clamp(state.game_rpm, 0.0f, 1.0f);
            out->shift_light = out->gear > 0 && out->rpm >= g_config.gearbox.shift_light_rpm;
        }
        g_last_engagement = out->engagement;
        apply_gearbox_output(*out);
    }
    const float forward = out ? invoke<natives::Vec3>(n.speed_vector, vehicle, true).y : 0.0f;
    // Only while the manual gearbox is working this car; otherwise the game's clutch is its own.
    physics_hook::Control control;
    if (out) {
        control.component = entity::component(g_vehicle_object, kDrivetrainComponent);
        control.vehicle = g_vehicle_object;
        control.engagement = out->engagement;
        control.reverse = out->gear == trans::kReverse && out->engine_on;
        // Unless reverse is held, the game shifts into it and works its clutch itself; the pedal can still open it.
        control.direct_clutch = g_config.direct_clutch && (g_config.hold_gear || out->gear != trans::kReverse);
        control.slip_clutch = control.direct_clutch && g_config.slip_clutch && !out->auto_shift;
        if (!out->engine_on && control.direct_clutch) {
            control.engagement = trans::dead_engine_clutch(out->engagement, speed > trans::kStandstillSpeed);
            control.slip_clutch = false; // exactly this grip
        }
        control.clutch_bite = g_config.clutch_bite;
        control.clutch_sync_time = g_config.clutch_sync_time;
        control.stalling = g_config.gearbox.stalling;
        control.launch_assist = g_config.launch_assist;
        control.launch_throttle = g_config.gearbox.launch_throttle;
        control.engine_inertia = g_config.engine_inertia;
        control.stall_lurch = g_config.stall_lurch;
        control.rolling_against = out->gear == trans::kReverse ? forward > kRollingAgainst : forward < -kRollingAgainst;
        control.coast_sound = g_config.coast_sound;
        control.flywheel = g_config.flywheel;
        control.rev_rise_time = g_config.rev_rise_time;
        control.rev_fall_time = g_config.rev_fall_time;
        control.free_roll = rolls_freely(*out, speed);
        control.brake = pad_hook::held_brake();
        control.pedals_known = pad_hook::latest().present;
        control.player_throttle = out->engine_on ? pad_hook::player_throttle() : 0.0f;
        control.player_brake = pad_hook::player_brake();
        if (g_config.hold_gear) {
            control.hold_reverse = out->gear == trans::kReverse;
            if (!control.hold_reverse) control.hold_gear = g_last_forward_gear;
        }
    }
    physics_hook::set_control(control);
    pad_hook::set_key_throttle(g_config.key_throttle_ramp && frame.key_throttle);
    if (!g_probe_running) route_input(out ? &*out : nullptr, speed); // the test works the handbrake itself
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
    if (!physics_hook::install(image)) mtlog::write("Neutral and clutch will cut the throttle instead of freeing the engine.");
    mtlog::write("Ready. F9 toggles manual mode, F8 opens the setup panel.");
    return true;
}

bool stop() {
    // Give the car back before unhooking: the next tick runs this, then we wait for it.
    queue([] {
        stop_tests("mod unloaded");
        g_stopping = true;
        physics_hook::set_control({});
        restore_power();
        route_input(nullptr, 0.0f);
        if (g_engine_held_off) set_engine(g_vehicle, true, false, false);
        g_engine_held_off = false;
        g_freezes.clear();
    });
    Sleep(200);
    if (!pad_hook::uninstall()) mtlog::write("Pad hook: a call may still be in flight.");
    if (!physics_hook::uninstall()) return false;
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
        stop_tests("auto-map started");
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
        // This drive says the field is the clutch, and found no RPM: an older RPM mapping of the
        // same field was wrong.
        if (r.clutch && !r.rpm && d.rpm && *d.rpm == r.clutch->spec) {
            mtlog::writef("Auto-map: %s is the clutch, not the rpm; rpm unmapped.", format_field_spec(*d.rpm).c_str());
            d.rpm.reset();
        }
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

void record_start() {
    queue([] {
        if (!g_vehicle_object) { notify("Get in a car first"); return; }
        stop_tests("restarted");
        if (!open_csv(L"telemetry.csv")) return;
        g_record_left = 30.0f;
        mtlog::write("Recording 30 s of driving.");
    });
}

void engine_test_start() {
    queue([] {
        if (!g_vehicle_object) { notify("Get in a car first"); return; }
        if (g_automap.active()) { notify("Stop auto-map first"); return; }
        if (!pad_hook::installed()) { notify("Pad hook not ready: press a pedal, then try again"); return; }
        if (invoke<float>(g_config.natives.entity_speed, g_vehicle) > 0.5f) { notify("Stop the car first"); return; }
        stop_tests("restarted");
        if (!open_csv(L"clutch-test.csv")) return;
        restore_power();
        route_input(nullptr, 0.0f);
        set_engine(g_vehicle, true, true, false);
        g_engine_held_off = false;
        g_freezes.clear();
        g_probe.start();
        g_probe_running = true;
        mtlog::write("Engine test started.");
    });
}

void set_feel(const Feel& feel, bool save) {
    queue([=] {
        g_config.clutch_sync_time = feel.clutch_sync_time;
        g_config.clutch_button_time = feel.clutch_button_time;
        g_config.flywheel = feel.flywheel;
        g_config.engine_inertia = feel.engine_inertia;
        g_config.stall_lurch = feel.stall_lurch;
        g_config.rev_rise_time = feel.rev_rise_time;
        g_config.rev_fall_time = feel.rev_fall_time;
        g_config.coast_sound = feel.coast_sound;
        if (save) save_config();
    });
}

void test_stop() {
    queue([] { stop_tests("stopped by you"); });
}

void reload_config() {
    queue([] { load_config(); notify("Settings reloaded"); mtlog::write("Settings reloaded."); });
}

} // namespace mod
