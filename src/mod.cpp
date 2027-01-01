#include "mod.hpp"

#include "core/log.hpp"
#include "dev/session.hpp"
#include "core/memory.hpp"
#include "core/platform.hpp"
#include "core/update.hpp"
#include "core/web.hpp"
#include "game/control_gate.hpp"
#include "game/drivetrain.hpp"
#include "game/entity.hpp"
#include "game/game_state.hpp"
#include "game/hook_switch.hpp"
#include "game/hooks.hpp"
#include "game/natives.hpp"
#include "game/pad_hook.hpp"
#include "game/physics_hook.hpp"
#include "game/trigger_effects.hpp"
#include "trans/at_wheel.hpp"
#include "trans/car_catalog.hpp"
#include "trans/car_feel.hpp"
#include "trans/gear_set.hpp"
#include "trans/limited.hpp"
#include "trans/not_driven.hpp"
#include "trans/getting_out.hpp"
#include "trans/left_steering.hpp"
#include "trans/parking.hpp"
#include "trans/redline.hpp"
#include "trans/handbrake.hpp"
#include "trans/starter.hpp"
#include "trans/theft.hpp"
#include "trans/clutch.hpp"
#include "trans/downshift.hpp"
#include "trans/drive_input.hpp"
#include "trans/engine_brake.hpp"
#include "trans/pedals.hpp"
#include "trans/rumble.hpp"
#include "trans/trigger_feel.hpp"
#include "trans/slide.hpp"
#include "input/corner_signals.hpp"
#include "input/dpad_hold.hpp"
#include "input/input.hpp"
#include "input/phone_use.hpp"
#include "input/runner_keys.hpp"
#include "input/wheel.hpp"
#include "menu/lesson.hpp"
#include "re/probe.hpp"
#include "trans/gearbox.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <sstream>
#include <utility>

namespace mod {
namespace {

using natives::Guid;
using natives::invoke;

constexpr std::size_t kCandidatePreview = 200;
constexpr float kScanRefreshSeconds = 0.25f;
constexpr float kGameHolds = 0.2f;     // handbrake the game gives a car; standing on flat ground it is 0.03 at most
constexpr float kRollingAgainst = 0.2f; // m/s
constexpr float kAutomapSampleSeconds = 1.0f / 30.0f;
constexpr float kAutomapResultSeconds = 0.5f;

// --- state owned by the game thread (tick) ---
Config g_config;
menu::Menu g_menu;
float g_save_in{-1.0f};     // seconds until a menu change is written, negative when saved
float g_hint_left{};        // seconds the tip about the menu stays
UpdateState g_update;
bool g_update_asked{};      // on its own, once per start of the game
float g_update_hint_left{}; // seconds the tip about a new version stays
std::string g_tip;          // answers something the player picked in the menu
float g_tip_left{};
menu::Lesson g_lesson;
menu::Lesson::Tip g_lesson_tip; // shown last
bool g_lesson_on{};         // it was on in the last tick
trans::Gearbox g_gearbox;
trans::SlideAmount g_slide;
float g_slide_now{};        // for recordings
input::Poller g_poller;
re::Scanner g_scanner;
re::Snapshot g_last_snapshot;
std::vector<FreezeView> g_freezes;
bool g_manual_enabled{};
hooks::Switch g_driving_hooks, g_wheel_hook;
bool g_phone{};             // the phone is in the hand: the buttons are its own
bool g_call{};              // it is at the ear: they are for driving, and View gives the game its own
game_state::ControlGate g_gate; // whether the game has the controls: a mod shop, a Pay 'n' Spray, a scene, the shot of a crash
bool g_resume{};            // the player has just got them back
bool g_stopping{};          // the car was handed back for unloading: do nothing more
Guid g_vehicle{};
std::uintptr_t g_vehicle_object{};
bool g_engine_held_off{};   // we turned the engine off with auto-start disabled
bool g_power_cut{};         // the power multiplier is below 1 because of us
bool g_engine_seen{};       // the clutch hook has worked on this car
bool g_no_reverse{};        // this one has no reverse gear, as bikes
bool g_engine_dead{};       // it could not be started: the pedals are the game's until it runs
float g_limited_time{};     // seconds this vehicle has driven without the clutch hook, negative once told
int g_limited_gears{trans::kLimitedGears};
bool g_handed{};            // the game drives it, though manual mode is on: see one_speed()
int g_vehicle_class{-1};    // of this vehicle, negative when unknown
float g_limited_speed{};    // m/s, top speed of this vehicle while it is limited
bool g_handbrake_on{};      // we are holding the car with SET_VEHICLE_HANDBRAKE
std::uintptr_t g_image_base{};
int g_last_forward_gear{1};
bool g_without_menu{};
double g_last_tick{};
float g_scan_refresh{};
std::string g_message;
float g_message_age{99.0f};
Match g_match{Match::None};
float g_match_age{99.0f};
float g_shift_up_age{99.0f}, g_shift_down_age{99.0f}; // since its button was pressed
input::DpadHold g_dpad;
float g_money_shift_age{99.0f};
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
int g_pending{};            // gear waiting for matching revs, for recordings
bool g_burnout_on{};        // SET_VEHICLE_BURNOUT is on because of us
std::ofstream g_csv;
float g_csv_time{};
float g_record_left{};
float g_rumble_time{-1.0f}; // into the rumble test, negative when it does not run
trans::RumbleMixer g_rumble;
trans::TriggerFeel g_trigger; // the gas trigger
trans::TriggerEffect g_trigger_now; // what the mod wants of it, for the recorder
trans::Rumble g_motors; // what the mod asked for last, for the recorder
dev::Session g_driver; // the test driver
trans::PeakTorque g_peak_torque;
trans::CarFeel g_feel; // of this car
trans::CarFacts g_facts;
trans::CarCharacter g_character;
bool g_character_told{};    // in the log, for this car
trans::GearSet g_gears;     // the real box in place of the game's, if any
float g_redline{};          // of this car's own dial, as a share of its engine's range; 0 when it is not known
int g_game_gears{};         // forward gears of the game's own box, 0 while unknown
trans::Starter g_starter;
trans::StartClutch g_start_clutch;
trans::EngineWatch g_engine_watch;
trans::TheftWatch g_theft;
trans::Handbrake g_brake;
trans::HandbrakeMemory<Guid> g_brakes; // of the cars left; those that are on also have the game's handbrake
bool g_seated{};            // the player has sat at this car's wheel
bool g_found_stalled{};     // the player left it stalled, and it has not run since
bool g_taken{};             // somebody else drove this car before the player
trans::RestHold g_rest;
bool g_rest_now{};
trans::Waker g_waker;
trans::DeadHold g_dead_hold;
// The car the player got out of, worked on while they are on foot.
struct LeftCar {
    Guid car{};
    bool ours{};        // the mod can work it: see handbrake_works()
    bool engine_dead{}; // it stalled
    int gear{};
    int forward_gear{1};
    float time{};       // seconds since
    bool ran{};         // the player had its engine running
};
LeftCar g_left;
trans::ClimbingOut g_climbing_out;
trans::GettingOut g_getting_out;
trans::LeftSteering g_left_steering;
std::filesystem::path g_csv_path;

// --- shared with the overlay thread ---
std::mutex g_publish_mutex;
HudState g_hud;
DebugState g_debug;
std::mutex g_command_mutex;
std::vector<std::function<void()>> g_commands;
std::mutex g_config_mutex; // guards the copy handed to the overlay
Config g_config_shared;

std::filesystem::path config_path() { return mtlog::data_directory() / "mt.ini"; }

void share_config() {
    std::lock_guard lock(g_config_mutex);
    g_config_shared = g_config;
}

void save_config() {
    g_save_in = -1.0f;
    share_config();
    // Written beside the old file and then swapped in: a crash halfway must not cost the player their settings.
    const auto path = config_path();
    auto fresh = path;
    fresh += ".tmp";
    std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
    out << serialize_config(g_config);
    out.close();
    if (!out) {
        mtlog::write("Settings not saved: could not write mt.ini.tmp.");
        return;
    }
    if (const auto error = platform::replace_file(fresh, path))
        mtlog::writef("Settings not saved: could not replace mt.ini (error %lu).", error);
}

void load_config() {
    g_warnings.clear();
    std::ifstream in(config_path(), std::ios::binary);
    if (!in) {
        g_config = default_config();
        save_config();
        mtlog::write("Wrote default settings to mt.ini.");
    } else {
        std::stringstream text;
        text << in.rdbuf();
        g_config = parse_config(text.str(), &g_warnings);
        for (const auto& warning : g_warnings) mtlog::write(warning);
    }
    g_gearbox.set_config(g_config.gearbox);
    share_config();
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

constexpr std::uint32_t kDrivetrainComponent = 16;
bool g_drove{}; // the manual gearbox has worked this car

void restore_power();
void release_handbrake();
void stop_tests(const char* reason);

void set_game_handbrake(Guid vehicle, bool on) {
    if (vehicle.valid() && invoke<bool>(g_config.natives.entity_exists, vehicle))
        invoke<void>(g_config.natives.set_handbrake, vehicle, on);
}

// Gives all cars that were left back to the game.
void release_parked() {
    for (const auto& car : g_brakes.cars()) if (car.on) set_game_handbrake(car.id, false);
    g_brakes.clear();
    g_left = {};
}

// The game does not step this vehicle's clutch, see limited.hpp. A sleeping car is not stepped either, but it has been before.
bool limited() { return physics_hook::installed() && !g_engine_seen; }

// Limited, with a single gear, there is nothing to shift. The one known, a crane on tracks, also steers by driving them, in
// neutral too. So the game keeps such a vehicle to itself.
bool one_speed() { return limited() && g_limited_gears == 1; }

// A plane, helicopter or boat: the mod does nothing in it.
bool games_own() { return trans::left_to_game(g_vehicle_class); }

// The handbrake is held in the car's physics: the game's native does not reach them while the mod works the pedals.
bool handbrake_works() { return !limited() && !g_engine_dead && physics_hook::drive_input_installed(); }

// The game's starter may turn the engine as well as ours.
bool engine_starting() { return g_starter.cranking() || g_engine_watch.starting(); }

// Nobody if the driver's seat is empty.
Guid driver_of(Guid vehicle) { return invoke<Guid>(g_config.natives.ped_in_vehicle_seat, vehicle, std::int32_t{-1}); }

void park_left(const char* why) {
    set_game_handbrake(g_left.car, true);
    g_brakes.remember(g_left.car, true, g_left.ours, g_left.engine_dead, g_left.ran);
    mtlog::writef("Handbrake on: %s.", why);
}

// The player got out: pulls the handbrake of a standing car, and lets a moving one roll out.
void leave_vehicle() {
    if (!g_manual_enabled || !g_drove || !g_vehicle.valid() || !invoke<bool>(g_config.natives.entity_exists, g_vehicle)) return;
    const auto& box = g_config.gearbox;
    const bool stalls = !g_engine_held_off && !limited() && trans::stalls_when_left(g_gearbox.gear(), box.stalling, box.auto_clutch);
    if (stalls) set_engine(g_vehicle, false, true, false);
    const float speed = invoke<float>(g_config.natives.entity_speed, g_vehicle);
    mtlog::writef("Left the car in gear %d at %.1f m/s%s.", g_gearbox.gear(), speed, stalls ? ": engine off" : "");
    g_left = {g_vehicle, handbrake_works(), stalls || g_engine_held_off || g_found_stalled,
        g_no_reverse && g_gearbox.gear() == trans::kReverse ? trans::kNeutral : g_gearbox.gear(), g_last_forward_gear, 0.0f, g_theft.ran()};
    if (!g_left.ours) return; // see watch_parked()
    if (g_brake.leave(speed)) park_left("got out");
    else g_brakes.remember(g_vehicle, false, true, g_left.engine_dead, g_left.ran);
}

float heading(Guid car) {
    const auto forward = invoke<natives::Vec3>(g_config.natives.forward_vector, car);
    return std::atan2(forward.y, forward.x) * 57.29578f;
}

// From here on the keys and buttons are for walking, though the player still counts as in the car.
bool watch_getting_out(Guid ped, bool is_driver, float speed, float dt) {
    using Told = trans::GettingOut::Told;
    const auto native = g_config.natives.exiting;
    const auto told = !is_driver || !natives::available(native) ? Told::Unknown : invoke<bool>(native, ped, g_vehicle) ? Told::Yes : Told::No;
    const bool before = g_getting_out.on();
    const bool now = g_getting_out.update(told, is_driver && !games_own(), g_climbing_out.on(), dt);
    if (now != before && g_vehicle.valid())
        mtlog::writef("Getting out: %s, at %.1f m/s, engine at %.0f rpm, told by %s.", now ? "yes" : "no", speed, physics_hook::engine().rpm,
            told == Told::Yes ? "the game" : "the car's controls");
    return now;
}

// The game goes on to steer a car while the player climbs out and after. It would curve, now and then back over them.
void straighten_left(bool drives, bool engine_runs, bool pulled, float speed, float dt) {
    static bool before = false;
    const auto game = physics_hook::game_inputs();
    const auto now = physics_hook::steering();
    const bool may_climb = drives && !g_getting_out.denied(); // or the wheels of somebody who stays would straighten
    if (!may_climb) g_climbing_out.reset();
    const bool climbing = may_climb && g_climbing_out.update({game.throttle, game.brake, game.handbrake, game.steer, game.stick}, pulled, speed, engine_runs);
    const bool left = !g_vehicle.valid() && g_left.car.valid() && g_manual_enabled;
    const auto vehicle = climbing ? g_vehicle_object : left ? entity::resolve_vehicle(g_left.car) : 0;
    const float steer = g_left_steering.update(now.steer + now.assist, vehicle != 0, dt);
    physics_hook::set_steering(vehicle, steer);
    if (climbing && !before)
        mtlog::writef("Climbing out at %.1f m/s, steering %.2f%+.2f, heading %.0f: %s.", speed, now.steer, now.assist, heading(g_vehicle),
            physics_hook::steering_installed() ? "straightening the wheels" : "the game steers, its code for it was not found");
    before = climbing;
}

// A car that has to be stolen first is the game's until its engine runs.
void watch_theft(Guid vehicle) {
    const auto& n = g_config.natives;
    if (!natives::available(n.needs_keys) || !natives::available(n.engine_running)) return;
    const bool before = g_theft.locked();
    g_theft.update(invoke<bool>(n.needs_keys, vehicle), invoke<bool>(n.engine_running, vehicle));
    if (g_theft.locked() && !before) {
        g_starter.stop();
        restore_power();
        mtlog::write("This car has to be stolen first: it is the game's until then.");
    }
    if (g_theft.released()) {
        g_gearbox.reset(true);
        g_engine_watch.enter(false, true);
        mtlog::writef("The car is stolen: engine %s.", g_theft.ran() ? "running" : "off");
    }
}

// Whether the player can steer once the engine runs. While the game still plays its part of getting in, it may drive but not steer.
void log_steering(bool drives, float speed, float dt) {
    static bool ran = false;
    static int mode = -1;
    static float left = 0.0f, since = 0.0f;
    const auto& n = g_config.natives;
    const bool runs = drives && natives::available(n.engine_running) && invoke<bool>(n.engine_running, g_vehicle);
    if (runs && !ran) {
        left = 10.0f;
        since = 0.0f;
        mode = -1;
    }
    ran = runs;
    if (!runs || left <= 0.0f) return;
    left -= dt;
    since += dt;
    const auto now = physics_hook::steering();
    if (now.mode == mode) return;
    mode = now.mode;
    mtlog::writef("Steering %.1f s after the start: mode %d (%s), %.2f of stick %.2f, wheels at %.2f rad, %.1f m/s.", since, mode,
        mode == 2 ? "the player's" : "not the player's", now.steer, physics_hook::game_inputs().stick, now.angle, speed);
}

// The player sits in a car: the one that was left is on its own from now on.
void leave_alone(Guid current) {
    if (!g_left.car.valid()) return;
    // Out of the mod's neutral it would drive off by itself: the game's gearbox is in a forward gear.
    if (!(current == g_left.car) && g_brakes.find(g_left.car) != std::optional(true) && invoke<bool>(g_config.natives.entity_exists, g_left.car) &&
        invoke<float>(g_config.natives.entity_speed, g_left.car) < trans::kStandstillSpeed)
        park_left("the player drives another car");
    g_left = {};
}

void watch_parked(float dt, Guid ped) {
    const auto& n = g_config.natives;
    const auto cars = g_brakes.cars(); // a copy: some are forgotten on the way
    for (const auto& car : cars) {
        if (!invoke<bool>(n.entity_exists, car.id)) {
            g_brakes.forget(car.id);
            continue;
        }
        const auto who = driver_of(car.id);
        if (!who.valid() || who == ped) continue;
        mtlog::write("Somebody is in a car that was left: its handbrake is theirs.");
        if (car.on) set_game_handbrake(car.id, false);
        g_brakes.forget(car.id);
        if (g_left.car == car.id) g_left = {};
    }
    if (!g_left.car.valid()) return;
    if (!invoke<bool>(n.entity_exists, g_left.car)) {
        g_left = {};
        return;
    }
    const float speed = invoke<float>(n.entity_speed, g_left.car);
    const bool braked = g_brakes.find(g_left.car) == std::optional(true);
    // One the mod cannot work would drive off by itself.
    if (!g_left.ours && !braked && speed < trans::kStandstillSpeed) park_left("a car the mod does not work has stopped");
    const float before = g_left.time;
    g_left.time += dt;
    if (g_config.developer_tools && g_left.time < 15.0f && static_cast<int>(before) != static_cast<int>(g_left.time)) {
        const auto object = entity::resolve_vehicle(g_left.car);
        const auto p = physics_hook::peek(object ? entity::component(object, kDrivetrainComponent) : 0);
        const auto engine = physics_hook::engine();
        const auto steered = physics_hook::steering();
        mtlog::writef("Left car after %.0f s: %.2f m/s, handbrake %d, stepped %d, input %.2f, game steers %.2f%+.2f in mode %d, wheels at %.2f rad, heading %.0f, game's gear %d, clutch %.2f, throttle %.2f.",
            g_left.time, speed, braked, engine.live, engine.inputs[3], steered.steer, steered.assist, steered.mode, steered.angle, heading(g_left.car), p.gear, p.clutch, p.throttle);
    }
}

// Nobody touches the pedals of the car that was left. Without the mod it would drive off in the game's forward gear.
physics_hook::Control left_control(float dt) {
    physics_hook::Control control;
    const auto object = g_left.car.valid() && g_left.ours ? entity::resolve_vehicle(g_left.car) : 0;
    if (!object) return control;
    const auto& n = g_config.natives;
    const float speed = invoke<float>(n.entity_speed, g_left.car);
    const bool moving = speed > trans::kStandstillSpeed;
    control.component = entity::component(object, kDrivetrainComponent);
    control.vehicle = object;
    // In gear a dead engine drags on it.
    const bool open = !g_left.engine_dead || g_left.gear == trans::kNeutral;
    const bool dead_hold = !open && g_dead_hold.update(1.0f, speed, dt);
    control.engagement = open || dead_hold ? 0.0f : trans::dead_engine_clutch(1.0f);
    control.direct_clutch = g_config.direct_clutch && (g_config.hold_gear || g_left.gear != trans::kReverse);
    control.forward = invoke<natives::Vec3>(n.speed_vector, g_left.car, true).y;
    control.rev_rise_time = g_config.rev_rise_time;
    control.rev_fall_time = g_config.rev_fall_time;
    control.pedals_known = true;
    control.parked = g_brakes.find(g_left.car) == std::optional(true) || dead_hold;
    control.free_roll = g_config.rollback && !dead_hold;
    const float slope = invoke<natives::Vec3>(n.forward_vector, g_left.car).z;
    control.hold = (g_rest.update(speed, slope, control.engagement) && control.free_roll) || (control.parked && open && !moving);
    if (g_config.hold_gear) {
        control.hold_reverse = g_left.gear == trans::kReverse;
        if (!control.hold_reverse) control.hold_gear = g_left.forward_gear;
    }
    return control;
}

void tell_handbrake(trans::Handbrake::Change change) {
    using Change = trans::Handbrake::Change;
    switch (change) {
    case Change::None: return;
    case Change::Set: notify("Handbrake on"); mtlog::write("Handbrake on: tap."); return;
    case Change::Released: notify("Handbrake off"); mtlog::write("Handbrake off: tap."); return;
    case Change::PulledAway: notify("Handbrake off"); mtlog::write("Handbrake off: pulled away."); return;
    case Change::FoundOn: mtlog::write("Handbrake on: found parked."); return;
    case Change::FoundOff: mtlog::write("Handbrake off: found running or rolling."); return;
    }
}

// Hands the car back to the game: engine allowed to auto-start again, nothing frozen.
void release_vehicle() {
    stop_tests("vehicle changed");
    g_starter.stop();
    restore_power();
    release_handbrake();
    leave_vehicle();
    if (g_vehicle.valid() && g_engine_held_off && invoke<bool>(g_config.natives.entity_exists, g_vehicle)) {
        set_engine(g_vehicle, false, true, false);
    }
    g_engine_held_off = false;
}

// Somebody else has taken the wheel, the player is still in the car. It must not be stopped and parked once they get out.
void hand_over() {
    stop_tests("somebody else drives");
    g_starter.stop();
    restore_power();
    release_handbrake();
    g_brake.release();
    if (g_engine_held_off) set_engine(g_vehicle, true, false, false);
    g_engine_held_off = g_engine_dead = false;
    g_drove = g_seated = false;
    g_gearbox.reset(true);
    mtlog::write("Somebody else has taken the wheel: the car is theirs.");
}

float tick_seconds() {
    const double now = platform::seconds();
    const float dt = g_last_tick != 0.0 ? static_cast<float>(now - g_last_tick) : 0.0f;
    g_last_tick = now;
    return std::clamp(dt, 0.0f, 0.25f);
}

DriveCut effective_drive_cut() {
    const auto& d = g_config.drivetrain;
    if (limited() && pad_hook::installed()) return DriveCut::Input;
    switch (d.drive_cut) {
    case DriveCut::Auto:
        if (physics_hook::engine().live) return DriveCut::Physics;
        if (d.clutch) return DriveCut::Clutch;
        if (pad_hook::installed()) return DriveCut::Input;
        if (d.throttle) return DriveCut::Throttle;
        return natives::available(g_config.natives.power_multiplier) ? DriveCut::Power : DriveCut::None;
    case DriveCut::Physics: return physics_hook::engine().live ? DriveCut::Physics : DriveCut::None;
    case DriveCut::Input: return pad_hook::installed() ? DriveCut::Input : DriveCut::None;
    case DriveCut::Clutch: return d.clutch ? DriveCut::Clutch : DriveCut::None;
    case DriveCut::Throttle: return d.throttle ? DriveCut::Throttle : DriveCut::None;
    case DriveCut::Power: return natives::available(g_config.natives.power_multiplier) ? DriveCut::Power : DriveCut::None;
    case DriveCut::None: return DriveCut::None;
    }
    return DriveCut::None;
}

const char* how_to_start() { return g_config.gearbox.start_with_gas ? "  -  clutch in + gas" : "  -  clutch in + start"; }

void release_handbrake() {
    if (g_handbrake_on && g_vehicle.valid() && invoke<bool>(g_config.natives.entity_exists, g_vehicle))
        invoke<void>(g_config.natives.set_handbrake, g_vehicle, false);
    g_handbrake_on = false;
}

bool held(const std::vector<keys::Binding>& bindings) {
    if (pad_hook::latest().buttons & keys::pad_buttons(bindings)) return true;
    for (const auto& b : bindings) if (b.kind == keys::Kind::Key && input::key_down(b.code)) return true;
    return false;
}

bool binds(const std::vector<keys::Binding>& bindings, keys::Kind kind) {
    for (const auto& b : bindings) if (b.kind == kind) return true;
    return false;
}

// A stalled engine in gear holds a standing car, as its compression would.
bool rolls_freely(const trans::GearboxOutput& out, float speed) {
    // Waiting in gear with the automatic clutch, the car stays put on a hill.
    if (g_config.gearbox.auto_clutch && out.gear != trans::kNeutral && out.engagement < 0.5f && speed <= trans::kStandstillSpeed) return false;
    return g_config.rollback && (out.engine_on || out.engagement < 0.5f || speed > trans::kStandstillSpeed);
}

// The wheel shifts while the manual gearbox works; the rest of the time it is the game's.
void claim_wheel(bool driving) {
    std::uint16_t wanted{};
    if (g_menu.listening()) {
        wanted = wheel::kUp | wheel::kDown;
    } else if (driving && !g_phone && !g_gate.wheel_open() && !g_getting_out.on()) {
        const auto add = [&wanted](const std::vector<keys::Binding>& list) {
            for (const auto& b : list) if (b.kind == keys::Kind::Wheel) wanted |= b.code;
        };
        const auto& b = g_config.bindings;
        for (const auto* list : {&b.shift_up, &b.shift_down, &b.neutral, &b.toggle_mod}) add(*list);
        if (!g_config.gearbox.auto_clutch) add(b.engine_start);
        for (const auto& gear : b.gears) add(gear);
    }
    wheel::claim(input::game_has_focus() ? wanted : std::uint16_t{});
}

constexpr std::uint16_t kGestureButton = 0x0200; // RB: the middle finger, or a weapon's trigger

// Hands the pedals to the manual gearbox (or back to the game when `out` is null).
// `drive` is how much of the gas a limited vehicle gets. `own_handbrake`: pulled with a button that is not the game's.
void route_input(const trans::GearboxOutput* out, float speed, float clutch_pedal = 0.0f, float drive = 1.0f, bool own_handbrake = false) {
    static bool no_gesture = false, starting = false, clutch_held = false;
    if (!out) {
        no_gesture = starting = clutch_held = false;
        pad_hook::set_routing(false, {}, {});
        release_handbrake();
        return;
    }
    const auto& b = g_config.bindings;
    trans::PedalContext context;
    context.gear = out->gear;
    // Only the Input method scales the throttle; others cut drive their own way.
    const auto cut = effective_drive_cut();
    context.engagement = cut == DriveCut::Input ? out->engagement * drive : 1.0f;
    context.forward = invoke<natives::Vec3>(g_config.natives.speed_vector, g_vehicle, true).y;
    context.allow_burnout = g_config.burnout && cut == DriveCut::Physics && out->engagement > 0.5f;
    context.free_engine = cut == DriveCut::Physics && out->engagement < 0.05f;
    context.free_revs = physics_hook::engine().free_revs;
    context.at_rest = g_rest_now;
    context.free_roll = cut == DriveCut::Physics && physics_hook::drive_input_installed() && rolls_freely(*out, speed);
    context.stalled = !out->engine_on;
    context.speed = speed;
    // Without a clutch pedal and stalling, those buttons stay the game's.
    const bool pedal = !g_config.gearbox.auto_clutch;
    pad_hook::Hidden hidden;
    const auto hide = [&hidden](const std::vector<keys::Binding>& list) {
        hidden.buttons |= keys::pad_buttons(list);
        hidden.keys |= runner_keys::bound_keys(list);
        for (const auto& k : list) if (k.kind == keys::Kind::Key && k.code < hidden.own_keys.size()) hidden.own_keys.set(k.code);
    };
    hide(b.shift_up);
    hide(b.shift_down);
    hide(b.neutral);
    for (const auto& gear : b.gears) hide(gear);
    for (const auto& k : b.handbrake) if (!input::games_handbrake(k)) hide({k});
    if (pedal) hide(b.clutch);
    // There is only something to start while the engine is dead. The press that starts it is not for the game either.
    starting = pedal && (!out->engine_on || g_engine_watch.stopped() || (starting && held(b.engine_start)));
    if (starting) hide(b.engine_start);
    // Working the clutch must not insult anyone. Pressed then, it stays blocked until it is let go.
    no_gesture = pedal && (clutch_pedal > 0.5f || (no_gesture && (pad_hook::latest().buttons & kGestureButton)));
    if (no_gesture) hidden.blocked = kGestureButton;
    // A clutch button held since before the radio or weapon wheel opened stays the mod's until it is let go.
    const bool wheel_open = g_gate.wheel_open();
    clutch_held = pedal && (clutch_held || !wheel_open) && held(b.clutch);
    if (g_phone || wheel_open) hidden = {};
    if (!g_phone && wheel_open && clutch_held) hide(b.clutch);
    hidden.left_trigger = pedal && binds(b.clutch, keys::Kind::PadLeftTrigger);
    hidden.right_trigger = pedal && binds(b.clutch, keys::Kind::PadRightTrigger);
    if (g_getting_out.on()) {
        hidden = {};
        no_gesture = starting = clutch_held = false;
    }
    pad_hook::set_routing(true, context, hidden);
    // Rolling the wrong way, the simulated brake slows the car smoothly; the handbrake only holds it.
    const bool want = g_brake.on() || (own_handbrake && !handbrake_works()) || (pad_hook::wants_handbrake() &&
        !(cut == DriveCut::Physics && physics_hook::drive_input_installed() && speed > trans::kStandstillSpeed));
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

// Once for every shift made without the game's help.
void judge_shift(const physics_hook::Engine& engine) {
    static std::uint32_t seen = 0;
    if (!engine.live || engine.shifts == seen) return;
    seen = engine.shifts;
    const float miss = std::fabs(engine.shift_miss) / engine.max_rpm;
    // Upshifts are only shown: nothing jolts the car then, and quick ones are rarely clean.
    if (!engine.shift_up) g_rumble.missed_match(miss, trans::kCleanMatch);
    if (!g_config.hud.shift_notice) return;
    const float perfect = engine.shift_up ? trans::kPerfectUpshift : trans::kPerfectMatch;
    const float clean = engine.shift_up ? trans::kCleanUpshift : trans::kCleanMatch;
    g_match = miss <= perfect ? Match::Perfect : miss <= clean ? Match::Good
        : engine.shift_miss < 0.0f ? Match::RevsLow : Match::RevsHigh;
    g_match_age = 0.0f;
}

void notice_money_shift(const physics_hook::Engine& engine) {
    static std::uint32_t seen = 0;
    if (!engine.live || engine.money_shifts == seen) return;
    seen = engine.money_shifts;
    g_money_shift_age = 0.0f;
    g_rumble.money_shift();
    notify("MONEY SHIFT");
    mtlog::writef("Money shift into %d.", g_gearbox.gear());
}

void apply_gearbox_output(const trans::GearboxOutput& out) {
    const auto& d = g_config.drivetrain;
    if (out.gear > 0) g_last_forward_gear = out.gear;
    // Neutral keeps a forward gear selected with the clutch open, as manual mods for RAGE do.
    const auto engine = physics_hook::engine();
    if (engine.live) g_no_reverse = engine.reverse_index < 0;
    const int reverse = engine.live ? engine.reverse_index : g_no_reverse ? -1 : 0;
    // The game looks its gear up in a table, which may be shorter than the box of ours.
    const int game_gear = out.gear == trans::kReverse ? d.reverse_gear_value
        : trans::gear_index(trans::game_gear(out.gear == trans::kNeutral ? g_last_forward_gear : out.gear, g_game_gears), reverse);
    // Writing both current and next gear each frame stops the automatic box from shifting.
    if (!limited() && !(g_no_reverse && out.gear == trans::kReverse)) {
        if (d.gear) drivetrain::write(g_vehicle_object, *d.gear, game_gear);
        for (const auto& copy : d.gear_copies) drivetrain::write(g_vehicle_object, copy, game_gear);
        if (d.next_gear) drivetrain::write(g_vehicle_object, *d.next_gear, game_gear);
    }
    apply_drive_cut(out.engagement);

    switch (out.event) {
    case trans::Event::Shifted:
        if (out.gear != trans::kNeutral && g_config.per_car_engine) {
            const auto& c = trans::character(g_character.kind);
            g_rumble.gear_in(c.thunk, c.click);
        }
        break;
    case trans::Event::Stalled:
        g_rumble.stall();
        g_starter.stop();
        set_engine(g_vehicle, false, true, true);
        g_engine_held_off = true;
        notify(std::string(g_money_shift_age < 1.0f ? "MONEY SHIFT" : "STALLED") + how_to_start());
        mtlog::write("Engine stalled.");
        break;
    case trans::Event::Started:
        set_engine(g_vehicle, true, false, false);
        g_engine_held_off = false;
        g_engine_dead = false;
        if (physics_hook::engine().live) g_starter.begin();
        notify("Starting...");
        mtlog::writef("Starting the engine: gear %d, clutch %.2f.", out.gear, 1.0f - out.engagement);
        break;
    case trans::Event::ShiftRefused: g_rumble.grind(false); notify("Clutch!"); break;
    case trans::Event::TooFastForReverse: notify("Too fast for R: brake first"); break;
    case trans::Event::OnTheGas: notify("Clutch, or lift off the gas!"); break;
    case trans::Event::TooFastForGear: notify("Too fast for that gear"); break;
    case trans::Event::Ground: g_rumble.grind(true); notify("Missed it: revs did not match"); break;
    case trans::Event::Rushed: g_rumble.rushed(); notify("Too quick: match the revs, or press the clutch again"); break;
    case trans::Event::StartRefused: notify("Clutch in or neutral to start"); break;
    default: break;
    }
}

// ---------- engine test and recorder ----------

// Drivetrain floats next to the gear in Scarlett 1.0.2.1. 0x70 looks like the clutch, and
// 0x64/0x68 like the RPM and its copy: the engine test decides.
constexpr std::uint32_t kFirstFloat = 0x60, kLastFloat = 0xD4;

FieldSpec drivetrain_float(std::uint32_t offset) {
    return {false, kDrivetrainComponent, offset, ValueType::F32};
}

bool open_csv(const std::string& name) {
    g_csv.close();
    g_csv.clear();
    g_csv_path = mtlog::data_directory() / name;
    g_csv.open(g_csv_path, std::ios::trunc);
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
        for (const char* value : {"driven", "speed", "radius", "brake", "handbrake", "drag"}) g_csv << ",w" << i << '_' << value;
    g_csv << ",drive_torque,drive_inertia,drive_limit,simulated,died,player_throttle,downshift,shift_miss,slide,slide_hold,slipping,money_shifts,pending,hold,sim_throttle,pos_x,pos_y,pos_z,parked,pulled,step,steer,clutch_pressed,clock,game_low,game_high,mod_low,mod_high,engine_brake,r2_game,r2_game_a,r2_game_b,r2_game_c,r2_mod,r2_mod_hz,touching";
    g_csv << '\n';
    return true;
}

// One row per frame, read before the mod writes anything: a field we wrote last frame that
// still holds our value was not overwritten by the game.
void write_csv_row(float dt, float speed, bool handbrake_held) {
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
        g_csv << ',' << w.driven << ',' << w.speed << ',' << w.radius << ',' << w.brake << ',' << w.handbrake << ',' << w.drag;
    for (const float value : e.drive) g_csv << ',' << value;
    g_csv << ',' << e.simulated << ',' << e.died << ',' << pad_hook::player_throttle()
          << ',' << e.downshift << ',' << e.shift_miss << ',' << g_slide_now << ',' << e.slide_hold << ',' << e.slipping
          << ',' << e.money_shifts << ',' << g_pending << ',' << g_rest_now << ',' << e.sim_throttle;
    const auto position = invoke<natives::Vec3>(n.entity_coords, g_vehicle, true);
    const auto digits = g_csv.precision(9); // millimetres, kilometres from the origin
    vec(position);
    g_csv.precision(digits);
    g_csv << ',' << g_brake.on() << ',' << handbrake_held;
    const auto& c = g_driver.controls();
    g_csv << ',' << (g_driver.driving() ? g_driver.step_name() : "drive") << ',' << c.steer << ',' << c.clutch;
    const auto digits_of_clock = g_csv.precision(14); // milliseconds, to find a frame of a film
    g_csv << ',' << std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    g_csv.precision(digits_of_clock);
    const auto game_motors = pad_hook::game_rumble();
    g_csv << ',' << game_motors.low << ',' << game_motors.high << ',' << g_motors.low << ',' << g_motors.high;
    g_csv << ',' << e.engine_brake;
    const auto r2 = trigger_effects::game_effect();
    g_csv << ',' << r2.kind << ',' << r2.values[0] << ',' << r2.values[1] << ',' << r2.values[2] << ','
          << static_cast<int>(g_trigger_now.amplitude) << ',' << static_cast<int>(g_trigger_now.frequency) << ',' << e.touching;
    g_csv << '\n';
}

// What the game tells about a vehicle the player got into, for limited() and the log.
void look_at_vehicle() {
    const auto& n = g_config.natives;
    const auto number = [](std::uint32_t offset) {
        return static_cast<int>(drivetrain::read(g_vehicle_object, {false, kDrivetrainComponent, offset, ValueType::I32}).value_or(-99.0));
    };
    const int count = number(0xE4);
    const float estimate = natives::available(n.estimated_max_speed) ? invoke<float>(n.estimated_max_speed, g_vehicle) : -1.0f;
    const int reverse = number(0xF4);
    g_facts = {};
    g_facts.vehicle_class = g_vehicle_class;
    g_facts.model = natives::available(n.entity_model) ? invoke<std::uint64_t>(n.entity_model, g_vehicle) : 0;
    g_limited_gears = trans::limited_gears(count, reverse);
    g_limited_speed = trans::limited_top_speed(estimate, g_config.gearbox.top_speed);
    mtlog::writef("Vehicle: class %d, top speed %.1f m/s, %d gears in all, reverse at %d.", g_vehicle_class, estimate, count, reverse);
}

// Told once per vehicle. Not at a standstill: a car that is asleep is not stepped either.
void notice_limited(float dt, float speed, int gear) {
    if (!limited()) g_limited_time = 0.0f;
    else if (g_limited_time >= 0.0f && speed > 2.0f && (g_limited_time += dt) >= 1.0f) {
        g_limited_time = -1.0f;
        notify(g_handed ? "One gear: the game drives this vehicle" : "Limited manual: no engine data for this vehicle");
        mtlog::writef("The game does not step this vehicle's clutch: limited to %d gears and %.1f m/s (gear %d, %.1f m/s).",
            g_limited_gears, g_limited_speed, gear, speed);
    }
}

void set_burnout(bool on) {
    if (on == g_burnout_on) return;
    if (g_vehicle.valid() && invoke<bool>(g_config.natives.entity_exists, g_vehicle))
        invoke<void>(g_config.natives.set_burnout, g_vehicle, on);
    g_burnout_on = on;
}

// How much faster than the road the fastest driven wheel turns, m/s.
float wheelspin(const physics_hook::Engine& engine, float speed) {
    float fastest = 0.0f;
    for (const auto& w : engine.wheels)
        if (w.driven > 0.0f) fastest = std::max(fastest, std::fabs(w.speed) * w.radius);
    return fastest - speed;
}

// Every tick, also with nothing to feel: that stops the motors. `out` is null unless the player drives.
void update_rumble(const trans::GearboxOutput* out, float dt, float speed = 0.0f) {
    g_trigger_now = {};
    if (g_rumble_time >= 0.0f) { // the test
        g_rumble_time += dt;
        if (g_rumble_time > 1.0f) g_rumble_time = -1.0f;
        g_motors = {0.8f, 0.8f};
        pad_hook::set_rumble(g_motors.low, g_motors.high);
        trigger_effects::set({6, 30});
        return;
    }
    if (!out) {
        g_rumble.reset();
        g_trigger.reset();
        trigger_effects::release();
        g_motors = {};
        pad_hook::set_rumble(0.0f, 0.0f);
        return;
    }
    const auto engine = physics_hook::engine();
    trans::RumbleInput in;
    in.engagement = out->engagement;
    in.bite = g_config.clutch_bite;
    in.rpm = engine.live && out->engine_on ? engine.rpm : 0.0f;
    in.wheel_rpm = engine.wheel_rpm;
    in.idle_rpm = engine.idle_rpm;
    in.rest_rpm = engine.rest_rpm;
    in.max_rpm = engine.max_rpm;
    in.in_gear = out->gear != trans::kNeutral && !g_config.gearbox.auto_clutch;
    in.slipping = engine.slipping;
    pad_hook::watch_game_rumble();
    const auto game = pad_hook::game_rumble();
    in.game_rumbling = std::max(game.low, game.high) > 0.01f;
    g_motors = g_rumble.update(in, g_config.rumble, dt);
    pad_hook::set_rumble(g_motors.low, g_motors.high);
    const float lost = engine.live ? trans::grip_lost(wheelspin(engine, speed), speed, g_slide_now) : 0.0f;
    if (!g_config.keyboard_active) g_trigger_now = g_trigger.update(in, pad_hook::player_throttle(), g_config.trigger_effects, lost, g_config.trigger_tyres);
    // With nothing to tell the trigger is the game's: "off" from here would silence the game's own effects.
    if (g_trigger_now.amplitude) trigger_effects::set(g_trigger_now);
    else trigger_effects::release();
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
        g_csv_path.filename().string().c_str());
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
    std::snprintf(text, sizeof(text), "%.0f rpm (idle %.0f, max %.0f, %.0f Nm), clutch %.2f, game's clutch %.2f, type %d",
        engine.rpm, engine.idle_rpm, engine.max_rpm, engine.peak_torque, engine.clutch, engine.game_clutch, engine.clutch_type);
    return text;
}

void see_engine(const physics_hook::Engine& engine) {
    if (g_engine_seen || !engine.live) return;
    g_engine_seen = true;
    mtlog::writef("Clutch hook is live on this car: %s.", engine_status(engine).c_str());
}

// What this car is like, once the game has told enough about it.
void know_car(const physics_hook::Engine& engine) {
    if (!engine.live || engine.game_gears <= 0) return;
    g_game_gears = engine.game_gears;
    g_facts.max_rpm = engine.max_rpm;
    g_facts.peak_torque = g_peak_torque.update(engine.peak_torque);
    g_facts.gears = engine.game_gears;
    g_facts.no_reverse = engine.reverse_index < 0;
    if (!g_character_told) g_character = trans::character_of(g_facts); // not again: its numbers change a little while it drives
    g_feel = g_config.per_car_engine ? trans::car_feel(g_character.kind, g_facts.peak_torque, g_facts.max_rpm) : trans::CarFeel{};
    g_redline = trans::redline_share(g_character.redline, engine.max_rpm);
    g_gears = g_config.real_gears && g_config.hold_gear
        ? trans::fit_gears(g_character.kind, g_character.gears, engine.game_first, engine.game_top, g_redline) : trans::GearSet{};
    if (g_gears.count > 0) g_last_forward_gear = std::min(g_last_forward_gear, g_gears.count);
    if (g_character_told) return;
    g_character_told = true;
    mtlog::writef("Model %016llX is a %s%s: engine x%.2f, revs x%.2f up and x%.2f down, lever %.2f s.", static_cast<unsigned long long>(g_facts.model),
        trans::character(g_character.kind).name, g_character.known ? "" : " by its numbers", g_feel.inertia, g_feel.rev_time, g_feel.fall_time, g_feel.lever);
    std::string gears;
    char text[16];
    for (int i = 1; i <= g_gears.count; ++i) {
        std::snprintf(text, sizeof(text), " %.2f", g_gears.ratio[i]);
        gears += text;
    }
    mtlog::writef("Its box: %d gears, %.2f to %.2f, in the game;%s.", engine.game_gears, engine.game_first, engine.game_top,
        g_gears.count > 0 ? gears.c_str() : " kept");
    if (g_redline > 0.0f) mtlog::writef("Its redline: %.0f of %.0f rpm.", g_character.redline, engine.max_rpm);
}

std::string test_status() {
    char text[96]{};
    if (g_probe_running)
        std::snprintf(text, sizeof(text), "Engine test: %s. Hands off.", re::probe_phase_name(g_probe.phase()));
    else if (g_driver.busy()) return g_driver.status_line();
    else if (g_csv.is_open())
        std::snprintf(text, sizeof(text), "Recording: %.0f s left. Drive and shift.", g_record_left);
    return text;
}

void refresh_scan(float dt) {
    g_scan_refresh -= dt;
    if (!g_scanner.active() || g_scan_refresh > 0.0f || !g_menu.shows_candidates()) return;
    g_scan_refresh = kScanRefreshSeconds;
    g_last_snapshot = drivetrain::snapshot(g_vehicle_object, g_config.game);
}

// The menu's changes work at once; the file is written when the player pauses for a moment.
void config_changed() {
    g_gearbox.set_config(g_config.gearbox);
    g_save_in = 1.0f;
    share_config();
}

void set_manual(bool on) {
    if (on == g_manual_enabled) return;
    stop_tests("manual mode toggled");
    g_starter.stop();
    g_manual_enabled = on;
    g_config.enabled = on;
    if (!on) {
        restore_power();
        g_brake.release();
        route_input(nullptr, 0.0f);
        release_parked();
        if (g_engine_held_off) set_engine(g_vehicle, true, false, false);
        g_engine_held_off = false;
    } else {
        g_gearbox.reset(true);
    }
    mtlog::write(on ? "Manual mode enabled." : "Manual mode disabled.");
}

// --- the update check, and pages in the browser ---

const std::string kVersion = MT_VERSION;

// Shown in the top left corner, on foot too.
void show_tip(std::string text) {
    g_tip = std::move(text);
    g_tip_left = 8.0f;
}

void check_update() {
    if (g_update.kind == UpdateState::Kind::Checking) return;
    g_update = {UpdateState::Kind::Checking, {}};
    web::fetch(update::kLatestUrl, [](const web::Answer& answer) {
        const auto latest = answer.status == 200 ? update::latest_release(answer.body) : std::nullopt;
        if (latest) mtlog::writef("Update check: the latest version is %s, this is " MT_VERSION ".", update::to_string(*latest).c_str());
        else mtlog::writef("Update check failed: %s.", answer.error.empty() ? ("status " + std::to_string(answer.status)).c_str() : answer.error.c_str());
        queue([latest] {
            const auto own = update::parse_version(kVersion);
            if (!latest || !own) g_update = {UpdateState::Kind::Failed, {}};
            else if (*latest > *own) g_update = {UpdateState::Kind::Available, update::to_string(*latest)};
            else g_update = {UpdateState::Kind::Current, {}};
        });
    });
}

void open_outside(const std::string& target, const char* opened, std::string failed) {
    web::open(target, [opened, failed = std::move(failed)](bool ok) {
        if (!ok) mtlog::write("The desktop could not open a page or folder.");
        queue([text = ok ? std::string(opened) : failed] { show_tip(text); });
    });
}

void open_page(const std::string& url, const char* address) {
    // The tip is for typing it in, without "https://".
    open_outside(url, "The page is open in your browser.", std::string("The browser did not open. The address is ") + (address + 8));
}

void open_log_folder() {
    const auto folder = platform::data_directory().u8string();
    open_outside(std::string(folder.begin(), folder.end()), "The folder with mt.log is open on your desktop.", on_pengvin()
        ? "The folder did not open. mt.log is in the mods folder, in .pengvin/data/gta6-manual-transmission"
        : "The folder did not open. mt.log is in %LOCALAPPDATA%\\gta6-mt");
}

// Tells once about each new version, where the ordinary tip about the menu is shown too.
std::string update_hint(bool is_driver) {
    if (g_update.kind != UpdateState::Kind::Available || !g_config.check_updates || g_config.update_told == g_update.latest || !is_driver) return {};
    if (g_update_hint_left <= 0.0f) g_update_hint_left = 10.0f;
    return "Manual Transmission " + g_update.latest + " is out. You find it in the menu, under Updates and Feedback.";
}

void update_told() {
    g_update_hint_left = 0.0f;
    g_config.update_told = g_update.latest;
    config_changed();
}

void run_menu_action(const menu::MenuAction& action) {
    using Kind = menu::MenuAction::Kind;
    switch (action.kind) {
    case Kind::AutomapStart: automap_start(); break;
    case Kind::AutomapApply: automap_apply(); break;
    case Kind::AutomapStop: automap_stop(); break;
    case Kind::EngineTest: engine_test_start(); break;
    case Kind::Record: record_start(); break;
    case Kind::RumbleTest: rumble_test_start(); break;
    case Kind::StopTest: test_stop(); break;
    case Kind::AssignField: assign_field(action.field, action.spec); break;
    case Kind::ClearField: clear_field(action.field); break;
    case Kind::ScanStart: scan_start(action.type); break;
    case Kind::ScanFilter: scan_filter(action.filter, action.a, action.b); break;
    case Kind::ScanClear: scan_clear(); break;
    case Kind::Freeze: freeze(action.spec, action.a); break;
    case Kind::Unfreeze: unfreeze(action.spec); break;
    case Kind::ReloadSettings: reload_config(); break;
    case Kind::CheckUpdate: check_update(); break;
    case Kind::GetUpdate: open_page(update::kDownloadPage, update::kDownloadPage); break;
    case Kind::ReportProblem: open_page(update::problem_page(kVersion), update::kIssuesPage); break;
    case Kind::SuggestIdea: open_page(update::idea_page(), update::kIssuesPage); break;
    case Kind::OpenLogFolder: open_log_folder(); break;
    }
}

// Holding View in a car gives the game its own buttons, and starts the menu's combos. On foot, in a plane and with the phone out
// it is the game's, so those combos do not work there.
void update_layer(menu::Input& input, bool in_world) {
    const auto& b = g_config.bindings;
    const bool active = in_world && g_vehicle.valid() && !games_own() && !g_phone && !g_menu.listening() && !g_getting_out.on();
    const auto layer = keys::pad_buttons(b.game_buttons);
    std::uint16_t chords{};
    const auto add = [&](std::uint16_t& combo, const std::vector<keys::Binding>& list, bool used) {
        const auto buttons = keys::pad_buttons(list);
        if (!(buttons & layer)) return;
        if (used) chords |= static_cast<std::uint16_t>(buttons & ~layer);
        if (!active) combo = 0;
    };
    add(input.open_combo, b.open_menu_pad, !g_without_menu);
    add(input.open_dev_combo, b.open_dev_pad, !g_without_menu && g_config.developer_tools);
    pad_hook::set_layer({active, layer, chords});
}

void update_menu(const menu::Input& input, float dt, bool allowed) {
    const bool was_open = g_menu.is_open();
    const auto result = g_menu.update(input, dt, allowed, g_config, g_debug); // only this thread writes g_debug
    pad_hook::set_captured(g_menu.captured());
    if (result.changed) {
        set_manual(g_config.enabled);
        config_changed();
    }
    if (result.action) run_menu_action(*result.action);
    if (g_menu.is_open() && !g_config.menu_hint_shown) {
        g_config.menu_hint_shown = true;
        g_hint_left = 0.0f;
        config_changed();
    }
    if (g_save_in >= 0.0f && ((g_save_in -= dt) <= 0.0f || (was_open && !g_menu.is_open()))) save_config();
}

// With manual mode off the game gets its own code back, except for what the menu needs. The wheel hook also serves the
// menu: to bind the wheel, and to know the button presses that a runner makes of it.
void switch_hooks(float dt) {
    if (!hooks::switchable()) return;
    const auto driving = g_driving_hooks.update(g_manual_enabled, dt);
    const auto wheel = g_wheel_hook.update(g_manual_enabled || g_menu.is_open(), dt);
    if (!driving && !wheel) return;
    bool ok = !driving || physics_hook::set_driving(*driving);
    ok = (!wheel || wheel::set_enabled(*wheel)) && ok;
    ok = hooks::apply() && ok;
    if (driving) mtlog::writef("Driving hooks %s%s.", *driving ? "in" : "out", ok ? "" : ": failed");
    if (!ok && driving && *driving) physics_hook::drop_driving();
}

// Told once, the first time the player sits in a car.
std::string menu_hint(float dt, bool is_driver) {
    if (g_config.menu_hint_shown || !is_driver) return {};
    if (g_hint_left <= 0.0f) g_hint_left = 10.0f;
    g_hint_left -= dt;
    if (g_hint_left <= 0.0f) {
        g_config.menu_hint_shown = true;
        config_changed();
        return {};
    }
    const auto key = keys::format_list(g_config.bindings.open_menu);
    const auto pad = keys::display_list(g_config.bindings.open_menu_pad, " + ");
    return key.empty() ? std::string{} : "Press " + key + (pad.empty() ? "" : ", or " + pad + ",") + " to set up Manual Transmission.";
}

// The lesson of the first drive. `out`: the manual gearbox works this car.
menu::Lesson::Tip lesson_tip(float dt, const trans::GearboxOutput* out, float speed, float throttle, float clutch) {
    if (g_config.lesson && !g_lesson_on) {
        g_lesson.restart();
        g_lesson_tip = {};
    }
    g_lesson_on = g_config.lesson;
    if (!g_config.lesson || !out || g_menu.is_open() || g_phone || g_call || g_without_menu) return {};
    if (g_engine_watch.stopped()) return g_lesson_tip; // in a moment it is known whether the game starts it
    menu::Lesson::Car car{out->gear, out->engagement, speed, out->engine_on, throttle, g_starter.cranking()};
    const auto engine = physics_hook::engine();
    car.matched = engine.live ? engine.wheel_rpm > 0.0f && engine.rpm >= engine.wheel_rpm - trans::kCleanMatch * engine.max_rpm : throttle > 0.1f;
    car.pedal = clutch;
    const auto pad = pad_hook::latest();
    const auto layer = keys::pad_buttons(g_config.bindings.game_buttons);
    car.layer = (pad.buttons & layer) != 0;
    car.weapons = (pad.layered & keys::pad_buttons(keys::parse_list("PAD_LB"))) != 0;
    auto tip = g_lesson.update(dt, car, g_config);
    if (tip.finished || (tip.menu_told && !g_config.menu_hint_shown)) {
        // Given up before its end, the ordinary tip about the menu follows.
        g_config.menu_hint_shown |= tip.menu_told;
        g_config.lesson = g_lesson_on = !tip.finished;
        config_changed();
    }
    g_lesson_tip = tip;
    return tip;
}

// The game shows these for as long as the button is held: left the car, up the people around, down the couple, right
// the view. The phone has its buttons there the whole time it is out, and the D-pad only moves around in it.
bool g_runner_centres{}; // platform::centred_menus

bool centred_menus() {
    const auto menus = g_config.hud.game_menus;
    return menus == GameMenus::Auto ? g_runner_centres : menus == GameMenus::Centred;
}

CornerMenu corner_menu() {
    using Dpad = input::DpadHold;
    if (g_phone) return CornerMenu::Phone;
    const auto open = g_dpad.open();
    return open & Dpad::kUp ? CornerMenu::People : open & Dpad::kDown ? CornerMenu::Couple : open & Dpad::kRight ? CornerMenu::View
        : open & Dpad::kLeft ? CornerMenu::Car : g_call ? CornerMenu::Call : CornerMenu::None;
}

// Asked of the game, as it may also switch them off by itself.
void read_indicators(HudState& hud) {
    const auto native = g_config.natives.indicator_on;
    if (!hud.visible || !natives::available(native)) return;
    hud.indicator_left = invoke<bool>(native, g_vehicle, true);
    hud.indicator_right = invoke<bool>(native, g_vehicle, false);
    static bool left = false, right = false;
    if (left == hud.indicator_left && right == hud.indicator_right) return;
    left = hud.indicator_left;
    right = hud.indicator_right;
    mtlog::writef("Indicators: left %s, right %s.", left ? "on" : "off", right ? "on" : "off");
}

// What the test driver works with. Its presses go through the controller hook and reach the gearbox like the player's.
void run_driver(float dt, float speed, bool in_world, bool paused = false) {
    dev::Scene scene;
    scene.ped = invoke<Guid>(g_config.natives.player_ped, std::int32_t{0});
    scene.vehicle = g_vehicle;
    scene.object = g_vehicle_object;
    const auto engine = physics_hook::engine();
    scene.driving = g_manual_enabled && g_vehicle_object && g_drove && !limited() && !g_handed && !g_automap.active() && !g_probe_running;
    scene.in_world = in_world;
    scene.paused = paused;
    scene.menu_open = g_menu.is_open();
    scene.phone = g_phone || g_call;
    scene.engine_runs = !g_gearbox.stalled() && engine.live && engine.rpm > 0.55f * engine.idle_rpm; // it creeps at 0.7
    if (g_vehicle_object) scene.forward = invoke<natives::Vec3>(g_config.natives.forward_vector, g_vehicle);
    auto& car = scene.car;
    const float level = std::hypot(scene.forward.x, scene.forward.y);
    if (level > 0.01f) {
        car.ahead_x = scene.forward.x / level;
        car.ahead_y = scene.forward.y / level;
    }
    car.speed = speed;
    car.rpm = engine.rpm;
    car.wheel_rpm = engine.wheel_rpm;
    car.max_rpm = engine.max_rpm;
    car.engagement = g_last_engagement;
    car.gear = g_gearbox.gear();
    car.going_in = g_pending;
    car.stalled = g_gearbox.stalled();
    g_driver.tick(dt, scene, g_config);
}

// Every test starts alike: in neutral, engine on, handbrake off.
void prepare_drive() {
    stop_tests("test driver");
    g_starter.stop();
    g_brake.release();
    g_gearbox.reset(true);
    set_engine(g_vehicle, true, true, false);
    g_engine_held_off = false;
}

bool record_drive(const std::string& name) {
    if (!open_csv(name)) return false;
    g_record_left = 600.0f; // the driver ends it
    return true;
}

// In the pause menu, a loading screen, a fade, after dying or while the game has the controls nothing of the mod shows.
void publish_hidden() {
    std::lock_guard lock(g_publish_mutex);
    g_hud.visible = false;
    g_hud.corner = CornerMenu::None;
    g_hud.inputs.visible = false;
    g_hud.menu = {};
    g_hud.status_card = false;
    g_hud.hint.clear();
    g_hud.lesson = {};
}

// What the developer pages and the status card show. Not for every tick: it is only gathered while one of them is open.
DebugState gather_debug(const physics_hook::Engine& engine, float speed, bool is_driver) {
    DebugState debug;
    debug.version = kVersion;
    debug.update = g_update;
    debug.natives_ready = natives::ready();
    debug.handler_count = natives::handler_count();
    debug.entity_ready = entity::ready();
    debug.component_types = entity::component_type_count();
    debug.in_vehicle = g_vehicle.valid();
    debug.is_driver = is_driver;
    debug.vehicle_object = g_vehicle_object;
    debug.speed = speed;
    debug.drive_cut = drive_cut_name(effective_drive_cut());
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
    static const std::string build_time = platform::build_time();
    debug.build_time = build_time;
    return debug;
}

// Only while the mod works the pedals: otherwise the last ones it saw may be old.
Inputs read_inputs(const input::Frame& frame) {
    const auto& b = g_config.bindings;
    const bool keyboard = g_config.keyboard_active;
    const auto picture = [keyboard](const std::vector<keys::Binding>& list) {
        const auto all = keys::glyphs_for(list, keyboard, "");
        return all.substr(0, all.find(']') + 1); // the first is enough
    };
    Inputs in;
    in.visible = true;
    in.has_clutch = !g_config.gearbox.auto_clutch;
    in.clutch = frame.driver.clutch_pedal;
    in.brake = pad_hook::player_brake();
    in.throttle = pad_hook::player_throttle();
    in.shift_up_age = g_shift_up_age;
    in.shift_down_age = g_shift_down_age;
    in.clutch_key = picture(b.clutch);
    in.throttle_key = picture(b.throttle);
    in.shift_up_key = picture(b.shift_up);
    in.shift_down_key = picture(b.shift_down);
    // The brake is the game's own button. A left trigger that is the clutch does not brake.
    if (keyboard) in.brake_key = "[S]";
    else if (!in.has_clutch || !binds(b.clutch, keys::Kind::PadLeftTrigger)) in.brake_key = "[PAD_LT]";
    return in;
}

void publish(const trans::GearboxOutput* out, float speed, bool is_driver, const input::Frame& frame, std::string hint, menu::Lesson::Tip lesson) {
    const auto engine = physics_hook::engine();
    auto status = test_status();
    DebugState debug;
    if (g_menu.is_open() || g_automap.active() || !status.empty()) debug = gather_debug(engine, speed, is_driver);
    debug.test_status = std::move(status);

    HudState hud;
    hud.menu = g_menu.view(g_config, debug);
    hud.status_card = debug.automap_active || !debug.test_status.empty();
    hud.hint = std::move(hint);
    hud.lesson = std::move(lesson);
    hud.drivetrain_mapped = g_config.drivetrain.gear.has_value();
    const bool driving = is_driver && g_vehicle_object && g_manual_enabled && !g_handed && !games_own() && !g_theft.locked();
    hud.visible = g_config.hud.enabled && driving;
    if (g_config.hud.inputs && driving && out && !g_engine_dead) hud.inputs = read_inputs(frame);
    hud.speed = speed;
    hud.vehicle = g_vehicle.high ^ g_vehicle.low;
    hud.vehicle_class = g_vehicle_class;
    hud.corner = corner_menu();
    hud.centred_menus = centred_menus();
    read_indicators(hud);
    hud.redline = trans::shift_point(g_redline, g_config.gearbox.shift_light_rpm);
    hud.message = g_message;
    hud.message_age = g_message_age;
    hud.match = g_match;
    hud.match_age = g_match_age;
    if (out) {
        hud.gear = out->lever ? out->pending : out->gear; // not through N on the way
        hud.rpm = out->rpm;
        hud.engagement = out->engagement;
        hud.stalled = !out->engine_on;
        hud.shift_light = out->shift_light;
        if (handbrake_works() && g_brake.state() != trans::Handbrake::State::Unknown)
            hud.handbrake = g_brake.on() || frame.handbrake ? HandbrakeLamp::On : HandbrakeLamp::Off;
        if (engine.live) hud.max_rpm = engine.max_rpm;
        hud.no_reverse = g_no_reverse;
        if (engine.live) hud.forward_gears = engine.game_gears;
        if (engine.live && engine.max_rpm > 0.0f && out->gear != trans::kNeutral && out->engagement < 0.95f && speed > 2.0f &&
            !g_config.gearbox.auto_clutch)
            hud.match_rpm = engine.wheel_rpm / engine.max_rpm;
        if (engine.live && engine.max_rpm > 0.0f && out->pending > 0)
            hud.match_rpm = engine.gear_rpm[out->pending] / engine.max_rpm;
    }

    std::lock_guard lock(g_publish_mutex);
    g_hud = std::move(hud);
    g_debug = std::move(debug);
}

// Reads the natives that tell what the phone is used for, and logs their changes. The names are VISE's.
// Do not ask for the cutscene here: that native crashes before the first script runs, and the game
// then never finishes loading (see natives::call_guarded).
void update_activity(Guid ped) {
    const auto& n = g_config.natives;
    struct State {
        bool active{}, task{};
        std::int32_t phone{};
        bool operator==(const State&) const = default;
    };
    static std::optional<State> last;
    State now;
    now.active = invoke<bool>(n.phone_active, ped);
    now.task = invoke<bool>(n.phone_task, ped, std::int32_t{0});
    now.phone = invoke<std::int32_t>(n.phone_state, ped);
    static input::PhoneWatch watch;
    const auto use = watch.update(now.task, now.phone, platform::now_ms());
    g_phone = use == input::PhoneUse::Screen;
    g_call = use == input::PhoneUse::Call;
    if (last && *last == now) return;
    last = now;
    mtlog::writef("Activity: phone active %d, task %d, state %d.", now.active, now.task, now.phone);
}

// Reads who has the controls, and steps back when it is the game. True while it is.
bool watch_control(float dt) {
    const auto& n = g_config.natives;
    const Guid ped = invoke<Guid>(n.player_ped, std::int32_t{0});
    if (!ped.valid() || !invoke<bool>(n.entity_exists, ped)) return g_gate.taken(); // the player is not in the world yet
    game_state::Signals now;
    if (natives::available(n.interior)) now.interior = invoke<std::int32_t>(n.interior, ped) > 0;
    // With manual mode off the hook that sees these is not in, and the last ones may be old.
    const auto inputs = physics_hook::game_inputs();
    now.car_held = g_manual_enabled && g_vehicle_object && inputs.throttle == 0.0f && inputs.brake == 0.0f && inputs.handbrake > kGameHolds;
    now.game_brakes = g_manual_enabled && g_vehicle_object && inputs.throttle == 0.0f && inputs.brake > 0.0f;
    if (now.game_brakes) {
        // The game makes the gas a brake, too, while the car rolls against its gear.
        const float forward = invoke<natives::Vec3>(n.speed_vector, g_vehicle, true).y;
        const bool against = g_gearbox.gear() == trans::kReverse ? forward > 0.0f : g_gearbox.gear() > 0 && forward < 0.0f;
        now.braking = pad_hook::player_brake() >= trans::kPedalReleased ||
            (against && pad_hook::player_throttle() >= trans::kPedalReleased);
    }
    if (natives::available(n.gameplay_cam)) now.gameplay_cam = invoke<bool>(n.gameplay_cam);
    if (natives::available(n.cinematic_cam)) now.cinematic_cam = invoke<bool>(n.cinematic_cam);
    if (natives::available(n.frame_time)) now.frame_time = invoke<float>(n.frame_time);
    if (natives::available(n.script_time_scale)) now.script_scale = invoke<float>(n.script_time_scale);
    const bool before = g_gate.taken();
    const bool taken = g_gate.update(now, dt);
    if (taken && !before) {
        stop_tests("the game has the controls");
        g_starter.stop();
        restore_power();
    }
    if (before && !taken) g_resume = true;

    struct State {
        bool interior{}, held{}, braked{}, gameplay{}, cinematic{}, slow{}, wheel{}, taken{};
        bool operator==(const State&) const = default;
    };
    static std::optional<State> last;
    const State state{now.interior, now.car_held, now.game_brakes && !now.braking, now.gameplay_cam, now.cinematic_cam, g_gate.slow(), g_gate.wheel_open(), taken};
    if (last && *last == state) return taken;
    last = state;
    mtlog::writef("Control: interior %d, car held %d (handbrake %.2f), braked by the game %d, gameplay cam %d, cinematic cam %d, time %s (slowest x%.2f, script x%.2f), wheel open %d -> %s.", state.interior, state.held, inputs.handbrake,
        state.braked, state.gameplay, state.cinematic, state.slow ? "slow" : "normal", g_gate.slowest(), now.script_scale, state.wheel, taken ? "the game's" : "the player's");
    return taken;
}

// Reads which menus the game was told to show in the corner, and logs the changes. Returns the D-pad buttons that open the same.
std::uint16_t read_corner_signals() {
    const auto native = g_config.natives.control_pressed;
    if (!natives::available(native)) return 0;
    const auto pressed = [native](std::uint32_t action) { return invoke<bool>(native, std::int32_t{0}, action); };
    const input::CornerSignals::Reading now{pressed(input::kPhoneAction), pressed(input::kHudAction),
        pressed(input::kCharacterAction), pressed(input::kRadioAction), g_gate.wheel_open()};
    static std::optional<input::CornerSignals::Reading> last;
    if (!last || !(*last == now))
        mtlog::writef("Menus: phone %d, hud %d, character %d, radio %d, wheel open %d.", now.phone, now.hud, now.character, now.radio, now.wheel_open);
    last = now;
    static input::CornerSignals signals;
    return signals.update(now);
}

void tick() {
    game_state::ticked();
    const float dt = tick_seconds();
    g_message_age += dt;
    g_match_age += dt;
    g_shift_up_age += dt;
    g_shift_down_age += dt;
    g_money_shift_age += dt;
    run_commands();
    if (g_stopping) return; // or this tick would hook the pad again behind stop()'s back

    // Presses made in the pause menu are read here too, so that none of them counts as new afterwards.
    auto frame = g_poller.poll(g_config, dt, g_menu.captured(), g_menu.listening());
    if (g_driver.driving()) {
        frame.keyboard = g_driver.keyboard();
        frame.key_throttle = frame.keyboard && frame.driver.throttle > 0.0f;
    }
    if (frame.keyboard != g_config.keyboard_active) {
        use_device(g_config, frame.keyboard);
        g_gearbox.set_config(g_config.gearbox);
        mtlog::writef("Driving with the %s.", frame.keyboard ? "keyboard" : "controller");
        share_config();
    }
    const float raw_throttle = frame.driver.throttle;
    const bool playstation = g_config.button_names == ButtonNames::PlayStation ||
        (g_config.button_names == ButtonNames::Auto && input::playstation_pad());
    if (playstation != keys::playstation_names()) mtlog::writef("Button names: %s.", playstation ? "PlayStation" : "Xbox");
    keys::use_playstation_names(playstation);
    // A pause shows by the car's physics standing still, as it does while the test driver holds the car to move it.
    const bool paused = game_state::paused() && !g_driver.travelling();
    const bool in_world = !paused && !invoke<bool>(g_config.natives.screen_faded_out) &&
        !invoke<bool>(g_config.natives.player_dead, std::int32_t{0});
    // The world goes on, but the car, the buttons and the screen are the game's.
    const bool taken = !paused && watch_control(dt);
    // The controller's own D-pad counts too, should the game not tell.
    const auto told = paused ? std::uint16_t{} : read_corner_signals();
    g_dpad.update(static_cast<std::uint16_t>(pad_hook::latest().passed | told), dt);
    const bool in_play = in_world && !taken;
    const bool rebinding = g_menu.listening();
    update_layer(frame.menu, in_play);
    update_menu(frame.menu, dt, in_play && !g_without_menu);
    if (rebinding || g_menu.listening()) { // these presses are for the menu, whatever they are bound to
        const float throttle = frame.driver.throttle;
        frame.driver = {};
        frame.driver.throttle = throttle;
        frame.toggle_mod = false;
        frame.handbrake = false;
    }
    if (paused) {
        g_driver.stop("the game is paused");
        // Beside a sleeping electric car nothing is simulated, which looks like a pause: moving the car or making another ends it. Nothing is driven meanwhile.
        if (g_config.developer_tools) run_driver(dt, 0.0f, false, !invoke<bool>(g_config.natives.screen_faded_out) &&
            !invoke<bool>(g_config.natives.player_dead, std::int32_t{0}));
        g_rumble_time = -1.0f;
        update_rumble(nullptr, dt);
        g_message_age -= dt;
        g_match_age -= dt;
        g_money_shift_age -= dt;
        physics_hook::keep_control();
        publish_hidden();
        return;
    }
    if (frame.toggle_mod && !taken) {
        set_manual(!g_manual_enabled);
        config_changed();
        notify(g_manual_enabled ? "Manual transmission ON" : "Manual transmission OFF");
    }
    switch_hooks(dt);

    if (!pad_hook::installed())
        pad_hook::install(g_image_base, g_config.game.gameinput_getter_rva, g_config.game.gameinput_global_rva);

    if (g_config.developer_tools && g_vehicle.valid()) pad_hook::log_buttons();

    const auto& n = g_config.natives;
    const Guid ped = invoke<Guid>(n.player_ped, std::int32_t{0});
    Guid vehicle{};
    if (ped.valid() && invoke<bool>(n.entity_exists, ped)) {
        vehicle = invoke<Guid>(n.vehicle_ped_is_in, ped, false);
        update_activity(ped);
    }
    // The poller has seen these presses, so the B that puts the phone away does not shift afterwards.
    // Nor do those made in the radio or weapon wheel.
    const bool games_buttons = g_phone || g_gate.wheel_open();
    if (games_buttons) frame.driver.shift_up = frame.driver.shift_down = frame.driver.neutral = frame.driver.engine_start = false;
    if (games_buttons) frame.driver.select = trans::kNoGear;
    if (games_buttons) frame.handbrake = false;
    // (Only whole GUIDs are compared: the low half is shared by every entity.)
    static bool was_driver = false;
    bool is_driver = false;
    Guid driver{}, last_driver{}; // the last one is who left the seat last: nobody in a car that spawned with its driver
    int own_seat = -1;
    if (vehicle.valid()) {
        driver = driver_of(vehicle);
        last_driver = invoke<Guid>(n.last_ped_in_vehicle_seat, vehicle, std::int32_t{-1});
        if (natives::available(n.seat_ped_is_using)) own_seat = invoke<std::int32_t>(n.seat_ped_is_using, ped);
        is_driver = trans::at_wheel(driver, ped, Guid{}, own_seat);
    }

    const bool entered = !(vehicle == g_vehicle);
    if (entered) {
        if (vehicle.valid()) {
            mtlog::writef("Entered vehicle %016llX:%016llX. Player %016llX:%016llX in seat %d, at the wheel %016llX:%016llX, before %016llX:%016llX -> driver: %s",
                vehicle.high, vehicle.low, ped.high, ped.low, own_seat, driver.high, driver.low, last_driver.high, last_driver.low,
                is_driver ? "yes" : "no");
        }
        release_vehicle();
        g_vehicle = vehicle;
        g_drove = false;
        g_seated = g_taken = g_found_stalled = false;
        g_brake.enter(std::nullopt);
        if (vehicle.valid()) leave_alone(vehicle);
        g_scanner.clear();
        g_last_snapshot.clear();
        g_freezes.clear();
        g_gearbox.reset(true);
        g_engine_watch = {};
        g_start_clutch.reset();
        g_theft = {};
        g_getting_out.reset();
        g_last_forward_gear = 1;
        g_engine_seen = false;
        g_engine_dead = false;
        g_no_reverse = false;
        // Known before anything below touches the vehicle.
        g_vehicle_class = vehicle.valid() && natives::available(n.vehicle_class) ? invoke<std::int32_t>(n.vehicle_class, vehicle) : -1;
        if (games_own()) mtlog::write("A plane, helicopter or boat: it is the game's.");
        g_limited_time = 0.0f;
        physics_hook::set_control({}); // or the last car's engine would pass for this one's
        g_peak_torque.reset();
        g_feel = {};
        g_character = {};
        g_character_told = false;
        g_gears = {};
        g_redline = 0.0f;
        g_game_gears = 0;
        if (g_automap.active()) {
            g_automap.stop();
            g_automap_result = {};
            notify("Auto-map stopped: vehicle changed");
        }
    }
    if (!entered && vehicle.valid() && is_driver != was_driver)
        mtlog::writef("Driver: %s. At the wheel %016llX:%016llX, player in seat %d.", is_driver ? "yes" : "no", driver.high, driver.low, own_seat);
    was_driver = is_driver;
    if (g_seated && driver.valid() && !(driver == ped)) hand_over();
    if (is_driver && last_driver.valid() && !(last_driver == ped) && !g_taken) {
        g_taken = true;
        mtlog::write("Somebody else drove this car before.");
    }
    watch_parked(dt, ped);
    if (is_driver && !g_seated && !games_own()) {
        g_seated = true;
        g_found_stalled = g_brakes.left_stalled(vehicle);
        g_engine_watch.enter(true);
        g_theft.enter(g_brakes.has_run(vehicle));
        const auto left = g_brakes.take(vehicle);
        g_brake.enter(left);
        g_handbrake_on = left == std::optional(true); // the game still has it on, until route_input() knows better
        if (!g_handbrake_on) set_game_handbrake(vehicle, false);
        if (left) mtlog::writef("The handbrake is %s, as it was left.", *left ? "on" : "off");
    }
    if (is_driver && !games_own()) watch_theft(vehicle);
    const bool resolved = g_vehicle_object != 0 && !entered;
    g_vehicle_object = vehicle.valid() ? entity::resolve_vehicle(vehicle) : 0;
    if (g_vehicle_object && !resolved) look_at_vehicle();
    physics_hook::watch_inputs(g_vehicle_object);

    const float speed = g_vehicle_object ? invoke<float>(n.entity_speed, vehicle) : 0.0f;
    const bool pulled = frame.handbrake;
    const bool getting_out = watch_getting_out(ped, is_driver, speed, dt);
    if (getting_out) {
        frame.driver.shift_up = frame.driver.shift_down = frame.driver.neutral = frame.driver.engine_start = frame.handbrake = false;
        frame.driver.select = trans::kNoGear;
        frame.driver.throttle = 0.0f;
        g_starter.stop(); // or it would ask for the engine again
    }
    const float gas = getting_out ? 0.0f : raw_throttle;
    if (g_config.developer_tools) run_driver(dt, speed, in_play);
    else g_driver.stop("developer tools off");
    write_csv_row(dt, speed, frame.handbrake);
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
    // (and its stalling) stays off; the gauge says so.
    // While auto-mapping the game's automatic box must shift on its own, so the gearbox is off.
    const bool manual = is_driver && g_vehicle_object && g_manual_enabled && d.gear && !g_automap.active() && !g_probe_running && !taken &&
        !g_theft.locked() && !games_own();
    const float game_dt = dt * g_gate.time_scale(); // what the car goes through takes as long as the world does
    if (manual && one_speed()) see_engine(physics_hook::engine()); // an ordinary car with one gear is the mod's from here on
    g_handed = manual && one_speed();
    if (g_handed) notice_limited(dt, speed, 1);
    // Without the gearbox the car is the game's. After a scene it is still parked.
    if (is_driver && g_vehicle_object && (!manual || g_handed) && !taken && !g_theft.locked()) g_brake.release();
    if (manual && std::exchange(g_resume, false) && (g_gate.after_scene() || speed < trans::kStandstillSpeed))
        g_gearbox.reset(!g_gearbox.stalled()); // in gear it would stall at once
    if (manual && !g_handed) {
        trans::VehicleSnapshot state;
        state.speed = speed;
        state.forward = invoke<natives::Vec3>(n.speed_vector, vehicle, true).y;
        const auto engine = physics_hook::engine();
        know_car(engine);
        state.lever_time = g_feel.lever;
        state.redline = trans::shift_point(g_redline, g_config.gearbox.shift_light_rpm);
        if (engine.live && engine.max_rpm > 0.0f) {
            state.game_rpm = engine.rpm / engine.max_rpm;
            if (g_gears.count > 0) state.game_top_gear = g_gears.count;
            else if (!d.top_gear && engine.game_gears > 0) state.game_top_gear = engine.game_gears;
            state.wheel_rpm = engine.wheel_rpm / engine.max_rpm;
            switch (g_starter.update(engine.rpm, engine.idle_rpm, game_dt)) {
            case trans::Starter::Result::Again:
                set_engine(g_vehicle, true, false, false);
                mtlog::writef("The engine does not run after %.1f s: asked again.", g_starter.time());
                break;
            case trans::Starter::Result::Instantly:
                set_engine(g_vehicle, true, true, false);
                mtlog::write("The engine still does not run: asked without the starter.");
                break;
            case trans::Starter::Result::Running:
                notify("Engine started");
                mtlog::writef("Engine running after %.1f s.", g_starter.time());
                break;
            case trans::Starter::Result::GaveUp:
                g_engine_watch.give_up();
                g_engine_dead = true;
                // Without stalling the gearbox would start it again at once, for ever.
                if (g_config.gearbox.stalling && !g_config.gearbox.auto_clutch) g_gearbox.set_running(false);
                notify("This engine does not start");
                mtlog::write("The engine did not start: the pedals are the game's until it runs.");
                break;
            default: break;
            }
            g_engine_watch.update(engine.rpm, engine.idle_rpm, !g_gearbox.stalled(), g_starter.cranking(), game_dt, driver == ped && !getting_out);
            if (g_engine_watch.running()) g_engine_dead = g_found_stalled = false;
            if (g_engine_watch.off() || (g_engine_watch.stopped() && frame.driver.engine_start)) {
                g_gearbox.set_running(false);
                notify(std::string("ENGINE OFF") + how_to_start());
                mtlog::write("The engine is off: it waits for the start key.");
            } else if (g_gearbox.stalled() && !g_engine_held_off && g_engine_watch.running()) {
                g_gearbox.set_running(true);
                mtlog::write("The game has started the engine.");
            } else if (const auto& box = g_config.gearbox; g_engine_watch.wants_start() && (box.auto_clutch || !box.stalling ||
                g_gearbox.gear() == trans::kNeutral || frame.driver.clutch_pedal >= box.clutch_shift_threshold)) {
                // In gear with the clutch out it would jump and stall.
                set_engine(g_vehicle, true, false, false);
                g_starter.begin();
                notify("Starting...");
                mtlog::writef("Starting the parked car's engine: gear %d, clutch %.2f.", g_gearbox.gear(), frame.driver.clutch_pedal);
            }
            // While the starter turns it there is nothing to stall yet.
            state.engine_simulated = engine.simulated || engine.own_stall || engine_starting();
            state.engine_died = engine.died && !engine_starting();
            for (int i = 1; i <= trans::kMaxGears; ++i) state.gear_rpm[i] = engine.gear_rpm[i] / engine.max_rpm;
            state.free_revs = g_config.direct_clutch && g_config.slip_clutch && pad_hook::latest().present;
            see_engine(engine);
        } else if (limited()) {
            state.no_engine = true;
            if (!d.top_gear) state.game_top_gear = g_limited_gears;
            // The gauge shows how much of the gear is used.
            const int gear = g_gearbox.gear();
            if (gear != trans::kNeutral)
                state.wheel_rpm = speed * static_cast<float>(g_limited_gears) /
                    (g_limited_speed * static_cast<float>(gear == trans::kReverse ? 1 : gear));
        } else if (d.rpm) {
            if (const auto rpm = drivetrain::read(g_vehicle_object, *d.rpm))
                state.game_rpm = static_cast<float>(*rpm) * d.rpm_scale;
        }
        if (d.top_gear && g_gears.count == 0) {
            if (const auto top = drivetrain::read(g_vehicle_object, *d.top_gear)) state.game_top_gear = static_cast<int>(*top);
        }
        out = g_gearbox.update(game_dt, frame.driver, state);
        g_drove = true;
        // The real engine speed holds with the clutch open too: no need to estimate it.
        if (engine.live && out->engine_on) {
            out->rpm = std::clamp(state.game_rpm, 0.0f, 1.0f);
            out->shift_light = out->gear > 0 && out->rpm >= state.redline;
        }
        g_last_engagement = out->engagement;
        g_pending = out->pending;
        judge_shift(engine);
        notice_money_shift(engine);
        apply_gearbox_output(*out);
        notice_limited(dt, speed, out->gear);
        if (handbrake_works()) {
            if (engine.live) tell_handbrake(g_brake.find(engine.rpm, engine.idle_rpm, g_taken));
            tell_handbrake(g_brake.update({frame.handbrake, out->gear != trans::kNeutral, out->engine_on && !engine_starting(), speed,
                out->engagement, g_config.clutch_bite, gas, getting_out ? 0.0f : pad_hook::player_brake()}, game_dt));
        } else if (g_engine_dead) {
            g_brake.release();
        }
    }
    const auto along = out ? invoke<natives::Vec3>(n.speed_vector, vehicle, true) : natives::Vec3{};
    const float forward = along.y;
    g_slide_now = g_slide.update(along.x, along.y, out && out->gear > 0, dt, frame.handbrake);
    // Only while the manual gearbox is working this car; otherwise the game's clutch is its own.
    physics_hook::Control control;
    bool dead_hold = false; // stalled in gear, the car stands: the brake does what the engine's compression would
    if (out) {
        control.component = entity::component(g_vehicle_object, kDrivetrainComponent);
        control.vehicle = g_vehicle_object;
        control.engagement = out->engagement;
        control.reverse = out->gear == trans::kReverse && out->engine_on;
        // Unless reverse is held, the game shifts into it and works its clutch itself; the pedal can still open it.
        control.direct_clutch = g_config.direct_clutch && (g_config.hold_gear || out->gear != trans::kReverse);
        control.slip_clutch = control.direct_clutch && g_config.slip_clutch && !out->auto_shift;
        if (!out->engine_on && control.direct_clutch) {
            // While the starter turns it the car is let go.
            if (handbrake_works() && !engine_starting()) dead_hold = g_dead_hold.update(out->engagement, speed, game_dt);
            else g_dead_hold.release();
            const auto engine = physics_hook::engine();
            const float here = out->gear > 0 && out->gear <= trans::kMaxGears ? engine.gear_rpm[out->gear] : 0.0f;
            control.engagement = dead_hold ? 0.0f
                : trans::dead_engine_clutch(out->engagement, here > 0.0f ? engine.gear_rpm[1] / here : 1.0f);
            control.slip_clutch = false; // exactly this grip
        } else if (engine_starting() && control.direct_clutch) {
            // Let out early it would hold the engine against the starter; at speed it drags as a stalled one does.
            control.engagement = speed > trans::kStandstillSpeed ? trans::dead_engine_clutch(out->engagement) : 0.0f;
            control.slip_clutch = false;
        }
        if (out->engine_on) g_dead_hold.release();
        if (out->engine_on && control.direct_clutch && !g_config.gearbox.auto_clutch && !limited()) {
            const auto engine = physics_hook::engine();
            control.engagement = std::min(control.engagement, g_start_clutch.update({engine_starting(), speed <= trans::kStandstillSpeed,
                1.0f - out->engagement, engine.rpm, engine.idle_rpm, g_config.clutch_bite, g_config.clutch_button_time}, game_dt));
        } else {
            g_start_clutch.reset();
        }
        control.clutch_bite = g_config.clutch_bite;
        control.clutch_sync_time = g_config.clutch_sync_time * g_feel.grab;
        const bool pedal = !g_config.gearbox.auto_clutch;
        control.stalling = pedal && g_config.gearbox.stalling;
        control.launch_assist = !pedal || g_config.launch_assist;
        control.launch_throttle = pedal ? g_config.gearbox.launch_throttle : trans::kAutoClutchThrottle;
        control.engine_inertia = g_config.engine_inertia * g_feel.inertia;
        control.stall_lurch = g_config.stall_lurch;
        control.rolling_against = out->gear == trans::kReverse ? forward > kRollingAgainst : forward < -kRollingAgainst;
        control.coast_sound = g_config.coast_sound;
        if (g_character.kind != trans::Kind::Electric && !limited())
            control.engine_brake = std::clamp(g_config.engine_braking, 0.0f, 2.0f) * trans::kEngineBrakeShare * g_facts.peak_torque;
        control.flywheel = g_config.flywheel * g_feel.kick;
        control.downshift_time = g_config.downshift_time * g_feel.drag;
        control.slide = g_slide_now;
        control.drift_momentum = g_config.drift_momentum;
        control.forward = forward;
        control.travel = std::hypot(along.x, along.y);
        control.rev_rise_time = g_config.rev_rise_time * g_feel.rev_time;
        control.rev_fall_time = g_config.rev_fall_time * g_feel.fall_time;
        // Stalled, it rolls out against the engine: the game's parking brake would cut the lurch off.
        const bool rolls_out = g_config.rollback && !out->engine_on && control.direct_clutch && !dead_hold;
        control.free_roll = rolls_freely(*out, speed) || rolls_out;
        g_rest_now = g_rest.update(speed, invoke<natives::Vec3>(n.forward_vector, vehicle).z, control.engagement) && control.free_roll;
        control.parked = g_brake.holds() || dead_hold;
        control.pulled = frame.handbrake;
        control.own_button = frame.own_handbrake;
        // On any slope then.
        if (g_brake.on() && !dead_hold && control.engagement < 0.05f && speed < trans::kStandstillSpeed) g_rest_now = true;
        control.hold = g_rest_now;
        control.brake = getting_out ? 0.0f : pad_hook::held_brake();
        control.pedals_known = pad_hook::latest().present;
        control.player_throttle = out->engine_on && !getting_out ? pad_hook::player_throttle() : 0.0f;
        control.player_brake = getting_out ? 0.0f : pad_hook::player_brake();
        control.keys = pad_hook::key_pedals();
        control.key_drive = trans::key_drive(control.player_throttle, control.player_brake, speed < trans::kStandstillSpeed,
            g_config.burnout && out->gear > 0);
        if (g_config.hold_gear) {
            control.hold_reverse = out->gear == trans::kReverse;
            if (!control.hold_reverse) control.hold_gear = g_last_forward_gear;
            control.gears = g_gears;
        }
        // The engine would push a vehicle without reverse forwards. With the clutch open only the game moves it back.
        if (g_no_reverse && out->gear == trans::kReverse) control.engagement = 0.0f;
        if (limited() || g_engine_dead) control.vehicle = 0; // the game's own inputs, with its speed limit and parking brake
        if (limited()) {
            control.free_roll = control.hold = g_rest_now = false;
            control.hold_reverse = false;
            control.hold_gear = 0;
            control.gears = {};
        }
    }
    if (g_handed) control.component = entity::component(g_vehicle_object, kDrivetrainComponent); // only to see whether it is stepped
    if (!out) {
        if (!vehicle.valid() && g_left.car.valid() && g_manual_enabled) control = left_control(game_dt);
        else g_rest.release();
        g_rest_now = false;
    }
    // Asleep the starter turns slowly or not at all.
    const bool starts = engine_starting() || g_start_clutch.active() || g_engine_watch.waiting() || g_engine_watch.turning();
    if (!out) g_waker = {};
    else if (g_waker.update((g_rest_now || dead_hold) && !starts, speed, control.engagement, engine_starting()) && natives::available(n.set_dynamic))
        invoke<void>(n.set_dynamic, vehicle, true);
    physics_hook::set_control(control);
    straighten_left(out.has_value(), out && out->engine_on && !engine_starting(), pulled, speed, game_dt);
    log_steering(is_driver && g_vehicle_object != 0, speed, dt);
    update_rumble(out && in_play ? &*out : nullptr, dt, speed);
    pad_hook::set_keyboard(frame.keyboard);
    pad_hook::set_key_throttle(g_config.key_throttle_ramp && frame.key_throttle && !games_own());
    float drive = 1.0f;
    if (out && limited())
        drive = trans::cap_drive(out->gear == trans::kReverse ? -forward : forward,
            trans::gear_cap(g_limited_speed, out->gear, g_limited_gears));
    if (!g_probe_running) // the test works the handbrake itself
        route_input(out && !g_engine_dead ? &*out : nullptr, speed, frame.driver.clutch_pedal, drive, frame.handbrake && frame.own_handbrake);
    claim_wheel(out.has_value());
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
    if (frame.driver.shift_up) g_shift_up_age = 0.0f;
    if (frame.driver.shift_down) g_shift_down_age = 0.0f;
    if (in_play) {
        const auto* gearbox = out ? &*out : nullptr;
        auto lesson = lesson_tip(dt, gearbox, speed, raw_throttle, frame.driver.clutch_pedal);
        if (!g_update_asked && g_config.check_updates && !g_without_menu) check_update();
        g_update_asked = true; // switched on later, it begins with the next start
        std::string hint;
        if (g_tip_left > 0.0f) {
            g_tip_left -= dt;
            hint = g_tip;
        } else if (!gearbox || !g_config.lesson) hint = menu_hint(dt, is_driver && g_vehicle_object && !games_own());
        if (hint.empty() && lesson.lines.empty() && !g_menu.is_open()) {
            hint = update_hint(is_driver);
            if (!hint.empty() && (g_update_hint_left -= dt) <= 0.0f) update_told();
        }
        publish(gearbox, speed, is_driver, frame, std::move(hint), std::move(lesson));
    } else {
        publish_hidden();
    }
}

// The tick keeps faulting: everything that would go on without it goes back to the game. No natives, they may be the cause.
void give_up() {
    g_stopping = true;
    physics_hook::set_control({});
    pad_hook::set_routing(false, {}, {});
    pad_hook::set_override(false, 0.0f);
    pad_hook::release_virtual();
    pad_hook::set_captured(0);
    pad_hook::set_layer({});
    wheel::claim(0);
    publish_hidden();
    trigger_effects::release();
    pad_hook::set_rumble(0.0f, 0.0f); // last: it calls into the game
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

void begin() {
    mtlog::start();
    mtlog::writef("---- GTA 6 Manual Transmission " MT_VERSION " starting (built %s) ----", platform::build_time().c_str());
    mtlog::writef("Runner: %s", platform::program().c_str());
    g_runner_centres = platform::centred_menus();
    if (g_runner_centres) mtlog::write("This runner keeps the game's menus in the middle 16:9 of a wider screen.");
    load_config();
    g_manual_enabled = g_config.enabled;
    g_driver.set_host({prepare_drive, record_drive, [] { stop_tests(nullptr); }, [] {
        g_gearbox.reset(!g_gearbox.stalled());
        g_brake.enter(true);
    }});
}

bool install(const memory::Image& image) {
    mtlog::writef("Game image at 0x%llX.", static_cast<unsigned long long>(image.base));
    g_image_base = image.base;
    if (!entity::initialize(image, g_config.game)) mtlog::write("Vehicle resolver unavailable; the mod will stay idle.");
    if (!natives::initialize(image, &tick, &give_up)) return false;
    if (!physics_hook::install(image)) mtlog::write("Neutral and clutch will cut the throttle instead of freeing the engine.");
    if (!wheel::install()) mtlog::write("The mouse wheel cannot shift.");
    g_driving_hooks = g_wheel_hook = hooks::Switch(g_manual_enabled);
    physics_hook::set_driving(g_manual_enabled);
    wheel::set_enabled(g_manual_enabled);
    if (!hooks::apply()) return false; // the tick runs from here on
    mtlog::write("Ready. The menu opens in the game.");
    return true;
}

void hand_back() {
    queue([] {
        g_driver.stop("mod unloaded");
        stop_tests("mod unloaded");
        g_rumble_time = -1.0f;
        update_rumble(nullptr, 0.0f);
        g_stopping = true;
        physics_hook::set_control({});
        restore_power();
        pad_hook::set_captured(0);
        wheel::claim(0);
        route_input(nullptr, 0.0f);
        if (g_engine_held_off) set_engine(g_vehicle, true, false, false);
        g_engine_held_off = false;
        release_parked();
        g_freezes.clear();
        save_pending();
    });
}

void without_menu() { g_without_menu = true; }

void save_pending() {
    if (g_save_in >= 0.0f) save_config();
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

void unfreeze(const FieldSpec& spec) {
    queue([spec] { std::erase_if(g_freezes, [&](const FreezeView& f) { return f.spec == spec; }); });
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
        notify(g_manual_enabled ? "Mapped! Manual transmission is live" : "Mapped! Turn it on in the menu");
    });
}

void record_start() {
    queue([] {
        if (!g_vehicle_object) { notify("Get in a car first"); return; }
        stop_tests("restarted");
        // Each has its own file, or the next one would overwrite it.
        const auto now = platform::local_time().date;
        char name[48]{};
        std::strftime(name, sizeof(name), "telemetry-%Y%m%d-%H%M%S.csv", &now);
        if (!open_csv(name)) return;
        g_record_left = 30.0f;
        mtlog::write("Recording 30 s of driving.");
    });
}

void rumble_test_start() {
    queue([] { g_rumble_time = 0.0f; });
}

void engine_test_start() {
    queue([] {
        if (!g_vehicle_object) { notify("Get in a car first"); return; }
        if (g_automap.active()) { notify("Stop auto-map first"); return; }
        if (!pad_hook::installed()) { notify("Pad hook not ready: press a pedal, then try again"); return; }
        if (invoke<float>(g_config.natives.entity_speed, g_vehicle) > 0.5f) { notify("Stop the car first"); return; }
        stop_tests("restarted");
        if (!open_csv("clutch-test.csv")) return;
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

void test_stop() {
    queue([] {
        g_driver.stop("stopped by you");
        stop_tests("stopped by you");
    });
}

void reload_config() {
    queue([] { load_config(); set_manual(g_config.enabled); notify("Settings reloaded"); mtlog::write("Settings reloaded."); });
}

} // namespace mod
