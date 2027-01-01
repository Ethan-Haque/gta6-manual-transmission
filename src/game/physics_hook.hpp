#pragma once

#include "core/memory.hpp"
#include "trans/gear_set.hpp"
#include "trans/gearbox.hpp"

#include <cstdint>
#include <string>

// GTA 6 simulates an engine with inertia and a slipping friction clutch, and its automatic box
// decides the clutch engagement in every physics step. Writing the clutch once per frame is
// therefore undone before it is used. This hooks the function that decides the engagement,
// right before the engine step, and lets the player open the clutch of their own car further.
// The same call also carries the real engine speed.
namespace physics_hook {

constexpr int kInputValues = 12;

// One wheel as the simulation left it, for recordings.
constexpr int kWheels = 4;
struct Wheel {
    float driven{};  // share of the engine's torque, 0: rolls along (the game then draws it from the car's speed)
    float speed{};   // its real rotation, rad/s
    float radius{};
    float brake{};   // brake torque
    float handbrake{};
    float drag{};    // a third torque that can stop it, of unknown origin
};

struct Engine {
    bool live{};           // the game stepped this car's clutch a moment ago
    float rpm{};
    float idle_rpm{};
    float rest_rpm{};      // where the engine settles now: less than idle while the car creeps in first
    float max_rpm{};
    float wheel_rpm{};     // engine speed the road, or driven wheels that spin faster, ask for in the selected gear
    float clutch{};        // engagement the game goes on to use, after our limit
    float game_clutch{};   // what the game had decided
    float throttle{};      // of the engine, as simulated
    float torque{};
    float peak_torque{};   // Nm, of this car now
    int clutch_type{};
    int top_gear{};        // forward gears in this car's box, 0 when unknown; ours when it has a gear set
    int game_gears{};      // the same in the game's own box
    float game_first{}, game_top{}; // ratios of its outer gears, final drive included
    int reverse_index{};   // of reverse in it, -1 for none, as on bikes: see trans::gear_index
    float engine_brake{};  // torque that the mod's engine braking puts on the wheels, Nm, 0 or negative
    float brake{};         // brake the simulation gets
    int touching{};        // wheels that are on something, as the brake step gets it
    float sim_throttle{};  // and throttle, negative in reverse
    float inputs[kInputValues]{}; // the game's drive inputs before our change: throttle, brake, ...
    Wheel wheels[kWheels]{};
    bool free_revs{};      // the clutch is open: revs and sound follow the player's pedal, whatever the game gets
    bool simulated{};      // pulling away: rpm is the mod's own engine, which can drop below idle
    bool died{};           // and it has: switch the engine off
    bool own_stall{};      // only that engine decides when it stalls, also while it is not simulated
    bool downshift{};      // simulated because of a downshift, see trans::DownshiftEngine
    std::uint32_t shifts{};     // made with the clutch and judged so far
    float shift_miss{};         // of the last one: revs above (positive) or below the wheels, rpm
    bool shift_up{};            // it was an upshift
    std::uint32_t money_shifts{}; // so far
    float gear_rpm[trans::kMaxGears + 1]{}; // engine speed the road asks for in each forward gear, 0 for none
    bool slide_hold{};          // simulated to keep a drift alive, see trans::SlideEngine
    bool slipping{};            // the game slips the clutch
    float drive[3]{}; // what the clutch gives the wheels: torque, inertia, limit of their acceleration
    std::uint32_t steps{}; // physics steps seen for the player's cars
};

// After natives::initialize (on Windows that starts MinHook). False if the code is not as expected; the mod
// then works as it did without this hook. They are in with the next hooks::apply(), except those of set_driving().
bool install(const memory::Image& image);
// The hooks that only driving with manual mode needs, with the next hooks::apply(). The clutch hook stays in: it tells
// when the game is paused, and changes nothing without set_control().
bool set_driving(bool on);
// After they could not be put in: the mod goes on as if the game's code had not been found.
void drop_driving();
// The names of the functions it would not find, empty if it knows them all. Changes nothing.
std::string missing(const memory::Image& image);
[[nodiscard]] bool installed() noexcept;
// Before natives::shutdown. False means a call may still be in flight: keep the DLL loaded.
bool uninstall();

struct Control {
    std::uintptr_t component{}; // the player's drivetrain component, 0 for none
    std::uintptr_t vehicle{};   // the vehicle object it belongs to, 0: leave its inputs alone
    float engagement{1.0f};     // clutch: 0 open .. 1 closed
    bool direct_clutch{};       // true: exactly this engagement; false: at most this
    bool slip_clutch{};         // with direct_clutch: slip, without the game's rev matching, until engine
                                // and wheels turn together
    float clutch_bite{};
    float clutch_sync_time{};
    bool stalling{};            // pulling away, see trans::LaunchConfig
    bool launch_assist{};
    float launch_throttle{};
    float engine_inertia{0.25f};
    float stall_lurch{1.0f};
    bool rolling_against{};     // the car rolls against the selected gear
    float rev_rise_time{0.5f};  // free revs, idle to limiter and back, in seconds
    float rev_fall_time{0.9f};
    float flywheel{1.0f};       // how much heavier the engine feels when the clutch drags it up
    float downshift_time{0.4f}; // seconds the clutch takes to drag it up 2000 rpm after a downshift
    float slide{};              // how much the car slides, 0..1
    float drift_momentum{};     // how long the revs last off the gas while it does, 0: as the game
    float forward{};            // road speed along the car, m/s
    float travel{};             // and of all its movement on the ground, sideways too
    float coast_sound{};        // load the engine sound hears off the throttle, 0 for the game's own
    float engine_brake{};       // Nm the engine drags with at maximum revs, on top of the game's, see trans::EngineBrake
    bool pedals_known{};        // the player's own pedals follow
    float player_throttle{};
    float player_brake{};
    bool keys{};                // the pedals are keys that the game reads itself, unrouted: see trans::DriveIntent
    float key_drive{};
    bool reverse{};             // R is selected: engage it before the throttle is pressed
    bool free_roll{};           // no automatic parking brake: gravity moves the car
    bool hold{};                // except now: it stands on a gentle slope at most, see trans::RestHold
    bool parked{};              // the handbrake is on
    bool pulled{};              // the player holds its button
    bool own_button{};          // which is not the game's, see trans::DriveIntent
    float brake{};              // brake at least this hard, 0..1, without the game's reverse input
    bool hold_reverse{};        // hold reverse, whatever pedal the game sees
    int hold_gear{};            // forward gear to hold instead of shifting automatically, 0 for none
    trans::GearSet gears{};     // with hold_gear: ratios to use in place of the game's
};
// Every tick. Expires after half a second without a refresh.
void set_control(const Control& control) noexcept;
// Instead of set_control while the game is paused: the car resumes with the clutch as it was.
void keep_control() noexcept;

// The drive inputs the game itself makes for a vehicle, also while the mod leaves it alone. Every tick; 0 for none.
void watch_inputs(std::uintptr_t vehicle) noexcept;
struct GameInputs { float throttle{}, brake{}, handbrake{}, steer{}, stick{}; }; // stick: the steering itself when no player drives
[[nodiscard]] GameInputs game_inputs() noexcept; // at its last step

// Turns the wheels of this vehicle to `steer` (-1..1, left positive) and leaves out the game's own steering and its steering
// assist. Every tick, expires like set_control(); 0 lets the game steer.
void set_steering(std::uintptr_t vehicle, float steer) noexcept;
// How the game steered the vehicle of set_steering() or watch_inputs() at its last step.
struct Steering {
    float steer{}, assist{}; // what it asked for: the wheels get the sum
    int mode{};              // 0: they turn the way the car moves
    float angle{};           // what the first steered wheel got after our change, radians
};
[[nodiscard]] Steering steering() noexcept;
[[nodiscard]] bool steering_installed() noexcept;

// The gearbox of a car that is not under control, for the log.
struct Peek {
    int gear{};
    float clutch{}, throttle{};
};
Peek peek(std::uintptr_t component) noexcept;
Engine engine() noexcept;
// The simulation of the car under control, 0 until its engine was stepped. For the test driver's dump.
std::uintptr_t simulation() noexcept;
[[nodiscard]] bool drive_input_installed() noexcept;

} // namespace physics_hook
