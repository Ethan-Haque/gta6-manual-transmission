#include "game/physics_hook.hpp"

#include "core/log.hpp"
#include "core/platform.hpp"
#include "game/game_state.hpp"
#include "game/hooks.hpp"
#include "game/patterns.hpp"
#include "trans/clutch.hpp"
#include "trans/downshift.hpp"
#include "trans/drive_input.hpp"
#include "trans/engine_brake.hpp"
#include "trans/engine_sound.hpp"
#include "trans/free_rev.hpp"
#include "trans/gear_hold.hpp"
#include "trans/launch.hpp"
#include "trans/parking.hpp"
#include "trans/pedals.hpp"
#include "trans/slide.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <optional>
#include <thread>

namespace physics_hook {
namespace {

using namespace patterns;

// kUpdateClutchPattern: clutch engagement update, Scarlett 1.0.2.1 (RVA 0x519D530).

// kUpdateGearPattern: automatic shifting, Scarlett 1.0.2.1 (RVA 0x51998F0): a wrapper that runs the CVT, or jumps to
// the stepped logic (0x5199C60). The latter is hooked: MinHook cannot decode the wrapper. Shifts of the player's car are left out while the manual box holds a gear.

constexpr std::uintptr_t kGearJump = 0x55; // `jmp` to the stepped logic, in the wrapper

// kStepVehiclePattern: vehicle simulation step, Scarlett 1.0.2.1 (RVA 0x518D020). It gets the driver's inputs, which
// the wheels, brakes, engine and gearbox all read afterwards.
constexpr std::uintptr_t kStepEntity = 0x08;                       // low 4 bits are flags
constexpr std::uintptr_t kInputThrottle = 0x10, kInputBrake = 0x14, kInputHandbrake = 0x1C; // the first of kInputValues floats
// Copies of the vehicle's controls (component 12). Writing them does not keep a car straight, see kSteerWheelsPattern.
constexpr std::uintptr_t kInputSteer = 0x20, kInputStick = 0x24;

// kSteerWheelsPattern: turns the wheels, Scarlett 1.0.2.1 (RVA 0x5135CA0), for both of the game's vehicle solvers. They get the steering
// plus the assist, times the lock. In mode 0, soon after the driver is out, they ignore both and turn the way the car moves.
constexpr std::uintptr_t kSteeredVehicle = 0x08; // low 4 bits are flags
constexpr std::uintptr_t kSteeredCount = 0x94, kSteeredWheels = 0x98, kWheelFlags = 0x1198, kWheelAngle = 0x12BC;
constexpr std::uint32_t kWheelSteers = 8;
constexpr int kMostWheels = 32;

// kUpdateBrakesPattern: wheel brakes, Scarlett 1.0.2.1 (RVA 0x5192470). `touching` is how many wheels are
// on something; in the air a car gets a tiny brake. `brake` is the pedal: what it does depends on the car's brakes. Only hooked for the engine braking.
constexpr std::uintptr_t kStepVehicle = 0x10, kVehicleGearbox = 0x2A8;

// kStepEnginePattern: engine and clutch step, Scarlett 1.0.2.1 (RVA 0x5198890), the last thing both of the game's vehicle
// solvers do to the engine.
constexpr std::uintptr_t kVehicleEngine = 0x2A0;
constexpr std::uintptr_t kEngineThrottle = 0x30, kEngineSpeed = 0x34, kEngineTorque = 0x3C,
    kEngineMax = 0x70, kEngineIdle = 0x74, kEngineOn = 0xEC;

// kMatchSpeedPattern: target speed of the game's rev matching, Scarlett 1.0.2.1 (RVA 0x2C6260), its only use. While the clutch
// slips, the drivetrain step has the engine work its own throttle to reach the wheels' speed, whatever the
// pedal does: it blips on downshifts and cuts on upshifts. (The engine's side, 0x519CB10, is not hooked:
// MinHook cannot decode its start.)
constexpr float kNoTargetSpeed = -1.0f; // the pedal works the throttle, as when the clutch does not slip

// kSoundStatePattern: collects what the engine sound goes by, Scarlett 1.0.2.1 (RVA 0x83E8E0). Its throttle comes from the
// vehicle's inputs (component 12), not from the engine. Only the sound reads the result.
constexpr std::uintptr_t kSoundOwnerCall = 0x1A; // `call` to the getter for the vehicle of a sound entity
constexpr std::uintptr_t kSoundSettings = 0x10, kSoundEntity = 0x40;
constexpr std::uintptr_t kEntityHandle = 0x9C;
constexpr std::uintptr_t kSoundRevs = 0x00, kSoundThrottle = 0x08, kSoundThrottle2 = 0x0C, kSoundEngineOn = 0x25;
// Flags of the two filters that smooth the revs and the throttle it hears; the game sets this one itself
// to let the next value through at once.
constexpr std::uintptr_t kSoundRevsFilter = 0x3AC, kSoundThrottleFilter = 0x3C0;
constexpr std::uint8_t kFilterSkip = 2;

// The gearbox starts 0x10 into the drivetrain component.
constexpr std::uintptr_t kGearboxOffset = 0x10;
// The step's wheels: settings at step +0x08, state in the vehicle simulation. Same layout in both solvers.
constexpr std::uintptr_t kStepSettings = 0x08, kWheelCount = 0x64, kWheelList = 0x2E8, kWheelStates = 0x1270,
    kWheelProfile = 0x1188, kWheelRadius = 0x1290, kProfileDriven = 0x08,
    kStateNextSpeed = 0x14, kStateSpeed = 0x18; // what the next step starts from, and the one before it
// The torques that can stop a wheel are in another list, whose entries are found by an index per wheel.
constexpr std::uintptr_t kTorqueCount = 0x6C4, kTorqueList = 0x6D0, kTorqueSize = 0x70, kTorqueIndex = 0x1320,
    kTorqueShare = 0x08, kTorqueDrive = 0x2C, kTorqueBrake = 0x38, kTorqueHandbrake = 0x3C, kTorqueDrag = 0x40;
constexpr int kMostTorques = 22; // where the next list begins
constexpr std::uintptr_t kClutchType = 0x50, kClutchRaw = 0x54, kClutchSmooth = 0x58, kClutchTarget = 0x60,
    kPeakTorque = 0x68, kClutchSlipping = 0x6C;
constexpr std::uintptr_t kRatios = 0x28, kFinalDrive = 0x78, kRatio = 0x84, kUpshiftTimer = 0xA0,
    kDownshiftTimer = 0xA4, kShiftTimer = 0xAC, kLastThrottle = 0xC0, kGear = 0xC4, kNextGear = 0xCC,
    kGearCount = 0xD4, kReverseGear = 0xE4;
constexpr float kRpmPerRadian = 9.5493f;
constexpr float kDifferentSpeeds = 0.03f; // of the maximum engine speed
constexpr std::uint64_t kStaleMs = 500;

using UpdateClutch = void (MT_GAMECALL*)(std::uintptr_t gearbox, float throttle, float brake, std::uint32_t handbrake,
                              float idle_speed, float max_speed, float engine_speed, float wheel_speed, float dt);

using UpdateGear = void (MT_GAMECALL*)(std::uintptr_t gearbox, float throttle, float idle_speed, float max_speed,
                            float engine_speed, std::uint32_t flag, float a, float b, float c, float d,
                            float e, float f, float dt, float g);

using StepVehicle = bool (MT_GAMECALL*)(std::uintptr_t mover, std::uintptr_t vehicle, std::uintptr_t input, float speed2, float dt);

using SteerWheels = void (MT_GAMECALL*)(std::uintptr_t simulation, float steer, float rear_steer, float assist, std::int32_t mode, std::uintptr_t velocities);

using UpdateBrakes = void (MT_GAMECALL*)(std::uintptr_t step, float throttle, float brake, float a, float b, float c,
                              float handbrake, float d, float e, std::int32_t touching, std::uint32_t g, float dt);

using StepEngine = void (MT_GAMECALL*)(std::uintptr_t step, float throttle, float brake, float handbrake, float dt);

using MatchSpeed = float (MT_GAMECALL*)(std::uintptr_t gearbox, float wheel_speed);

using SoundState = void (MT_GAMECALL*)(std::uintptr_t sound, std::uintptr_t state);
using SoundOwner = std::uintptr_t (MT_GAMECALL*)(std::uintptr_t entity);

void* g_match_target{};
MatchSpeed g_match_original{};
void* g_sound_target{};
SoundState g_sound_original{};
SoundOwner g_sound_owner{};
void* g_engine_target{};
StepEngine g_engine_original{};
void* g_steer_target{};
SteerWheels g_steer_original{};
void* g_brake_target{};
UpdateBrakes g_brake_original{};
void* g_step_target{};
StepVehicle g_step_original{};
void* g_gear_target{};
UpdateGear g_gear_original{};
void* g_target{};
UpdateClutch g_original{};
// Written for every vehicle of the game on every physics thread, so on a cache line of its own: what stands beside it is read as often.
struct InFlight { std::atomic<std::uint32_t> count{}; char rest[60]{}; };
alignas(64) InFlight g_in_flight_line;
auto& g_in_flight = g_in_flight_line.count;

// Written by the tick.
std::atomic<std::uintptr_t> g_straight_vehicle{};
std::atomic<float> g_straight_steer{};
std::atomic<std::uint64_t> g_straight_tick{};
std::atomic<std::uintptr_t> g_gearbox{};
std::atomic<float> g_limit{1.0f};
std::atomic<bool> g_direct{}, g_slip_wanted{};
std::atomic<float> g_bite{}, g_sync_time{}, g_coast_sound{}, g_rev_rise{0.5f}, g_rev_fall{0.9f}, g_flywheel{1.0f}, g_downshift_time{0.4f};
std::atomic<float> g_slide{}, g_drift_momentum{}, g_forward{}, g_travel{}, g_engine_brake{};
std::atomic<bool> g_stalling{}, g_launch_assist{}, g_rolling_against{};
std::atomic<float> g_launch_throttle{}, g_engine_inertia{0.25f}, g_stall_lurch{1.0f};
std::atomic<std::uint32_t> g_vehicle_handle{};
std::atomic<int> g_hold_gear{};
std::atomic<bool> g_hold_reverse{};
std::atomic<int> g_own_gears{}; // forward gears of the box that replaces the game's, 0 for none
std::atomic<float> g_own_ratios[trans::kMaxGears + 1]{};
std::atomic<bool> g_free_roll{}, g_hold{}, g_parked{}, g_pulled{}, g_own_button{}, g_reverse{}, g_pedals_known{};
std::atomic<float> g_player_throttle{}, g_player_brake{}, g_key_drive{};
std::atomic<bool> g_keys{};
std::atomic<std::uintptr_t> g_vehicle{};
std::atomic<std::uintptr_t> g_watched{}; // see watch_inputs()
std::atomic<float> g_brake{};
std::atomic<std::uint64_t> g_limit_tick{};

// Written by the physics step.
std::atomic<float> g_rpm{}, g_idle{}, g_max{}, g_wheel{}, g_clutch{}, g_game_clutch{};
std::atomic<float> g_engine_throttle{}, g_engine_torque{};
std::atomic<float> g_peak_torque{};
std::atomic<int> g_type{}, g_top_gear{}, g_reverse_index{}, g_game_gears{};
std::atomic<float> g_game_first{}, g_game_top{};
std::atomic<std::uintptr_t> g_foreign_ratio{}; // gearbox whose ratio is ours, not one of the game's
std::atomic<float> g_engine_brake_used{}; // torque it puts on the wheels, Nm
std::atomic<float> g_brake_used{}, g_throttle_used{};
std::atomic<int> g_touching{};
std::atomic<float> g_inputs[kInputValues]{};
std::atomic<std::uint32_t> g_steps{};
std::atomic<std::uintptr_t> g_seen{};
std::atomic<std::uintptr_t> g_simulation{}, g_simulation_gearbox{}; // the vehicle simulation, and the gearbox it had
std::atomic<std::uint64_t> g_seen_tick{};

// The game keeps its clutch target between steps and does not always decide it anew. It gets its
// own value back before each step, or a car left with the clutch pressed could stay disengaged.
std::atomic<std::uintptr_t> g_changed{}; // gearbox whose target holds our value
std::atomic<float> g_game_target{1.0f};

// Only touched by the step of the player's own car.
trans::SlipClutch g_slip;
std::uintptr_t g_slip_gearbox{};
int g_slip_gear{};
float g_slip_speed{-1.0f}; // of the engine after the last step with a slipping clutch, negative for none
std::atomic<bool> g_own_revs{}; // the player's clutch slips: no rev matching
std::atomic<bool> g_open{};     // it is fully open: only the pedal moves the revs
trans::LaunchEngine g_launch;   // only touched by the step of the player's own car
std::atomic<bool> g_simulated{}, g_died{}, g_own_stall{};
std::atomic<float> g_simulated_rpm{}, g_rest_rpm{};
trans::DownshiftEngine g_downshift; // only touched by the step of the player's own car
int g_locked_gear{};                // the last one the car was driven in, see gear_taken
std::atomic<bool> g_downshifting{};
trans::UpshiftJudge g_upshift;      // only touched by the step of the player's own car
std::atomic<std::uint32_t> g_shifts{}, g_money_shifts{};
std::atomic<float> g_shift_miss{};
std::atomic<bool> g_shift_up{};
std::atomic<float> g_gear_rpm[trans::kMaxGears + 1]{};
trans::SlideEngine g_slide_engine; // only touched by the step of the player's own car
std::atomic<bool> g_slide_hold{}, g_slipping{};
trans::EngineBrake g_engine_braking; // only touched by the step of the player's own car
trans::FreeRev g_free_rev;      // only touched by the step of the player's own car
// Standing with the clutch open the game's engine is left at idle: from half its range up it keeps the car awake in the
// physics, and awake it creeps. The real revs go on here, for everything that reads them.
std::atomic<std::uintptr_t> g_resting{}; // the gearbox of the car this is done to
float g_resting_speed{};                 // rad/s, only touched by the step of the player's own car

// Only touched by the sound update of the player's own car.
trans::CoastSound g_coast;
std::uint64_t g_coast_tick{};

float& field(std::uintptr_t gearbox, std::uintptr_t offset) { return *reinterpret_cast<float*>(gearbox + offset); }

int& integer(std::uintptr_t gearbox, std::uintptr_t offset) { return *reinterpret_cast<int*>(gearbox + offset); }

// The tick controls this gearbox and is still running.
bool controlled(std::uintptr_t gearbox) {
    return gearbox && gearbox == g_gearbox.load(std::memory_order_acquire) &&
        platform::now_ms() - g_limit_tick.load(std::memory_order_acquire) < kStaleMs;
}

// And the clutch step has run for it, which decides everything the other hooks go by. Without it those values are the last car's:
// some vehicles, a crane for one, never get there.
bool stepped(std::uintptr_t gearbox) { return controlled(gearbox) && g_seen.load(std::memory_order_relaxed) == gearbox; }

// The ratio of a forward gear, final drive included: ours, or the game's. 0 when there is none.
float ratio_of(std::uintptr_t gearbox, int gear) {
    if (const int own = g_own_gears.load(std::memory_order_acquire); own > 0)
        return gear >= 1 && gear <= own ? g_own_ratios[gear].load(std::memory_order_relaxed) : 0.0f;
    const auto* ratios = *reinterpret_cast<const float* const*>(gearbox + kRatios);
    const int reverse = integer(gearbox, kReverseGear), index = trans::gear_index(gear, reverse);
    return ratios && reverse >= -1 && gear >= 1 && index < integer(gearbox, kGearCount) ? ratios[index] * field(gearbox, kFinalDrive) : 0.0f;
}

// The game goes on with a gear of its own: it must not keep a ratio that no gear of it has.
void give_ratio_back(std::uintptr_t gearbox) {
    if (!gearbox || g_foreign_ratio.load(std::memory_order_relaxed) != gearbox) return;
    g_foreign_ratio.store(0, std::memory_order_relaxed);
    const auto* ratios = *reinterpret_cast<const float* const*>(gearbox + kRatios);
    const int gear = integer(gearbox, kGear);
    if (ratios && gear >= 0 && gear < integer(gearbox, kGearCount) && field(gearbox, kRatio) > 0.0f && ratios[gear] > 0.0f)
        field(gearbox, kRatio) = ratios[gear] * field(gearbox, kFinalDrive);
}

// Selects the held gear the way the game's own shift does. False when the game must do it: the
// car changes between forward and reverse (the game passes through a zero ratio there, which it divides by unless it does it itself).
bool hold_gear(std::uintptr_t gearbox, float throttle) {
    const int reverse = integer(gearbox, kReverseGear);
    const bool backwards = g_hold_reverse.load(std::memory_order_relaxed);
    const int wanted = g_hold_gear.load(std::memory_order_relaxed);
    const bool own = !backwards && g_own_gears.load(std::memory_order_acquire) > 0;
    const int known = own ? trans::game_gear(wanted, trans::forward_gears(integer(gearbox, kGearCount), reverse)) : wanted;
    const int gear = backwards ? reverse : trans::gear_index(known, reverse);
    const auto* ratios = *reinterpret_cast<const float* const*>(gearbox + kRatios);
    if (!ratios || reverse < -1 || gear < 0 || gear >= integer(gearbox, kGearCount) || (!backwards && wanted <= 0)) return false;
    const float ratio = own ? ratio_of(gearbox, wanted) : ratios[gear] * field(gearbox, kFinalDrive);
    if (backwards ? !(ratio < 0.0f) : !(ratio > 0.0f)) return false;
    integer(gearbox, kGear) = gear;
    integer(gearbox, kNextGear) = gear;
    field(gearbox, kRatio) = trans::next_ratio(field(gearbox, kRatio), ratio);
    if (own) g_foreign_ratio.store(gearbox, std::memory_order_relaxed);
    else if (g_foreign_ratio.load(std::memory_order_relaxed) == gearbox) g_foreign_ratio.store(0, std::memory_order_relaxed);
    field(gearbox, kLastThrottle) = throttle;
    field(gearbox, kUpshiftTimer) = field(gearbox, kDownshiftTimer) = field(gearbox, kShiftTimer) = 0.0f;
    return true;
}

void MT_GAMECALL update_gear_hook(std::uintptr_t gearbox, float throttle, float idle_speed, float max_speed, float engine_speed,
                      std::uint32_t flag, float a, float b, float c, float d, float e, float f, float dt, float g) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    if (!stepped(gearbox) || !hold_gear(gearbox, throttle)) {
        give_ratio_back(gearbox);
        g_gear_original(gearbox, throttle, idle_speed, max_speed, engine_speed, flag, a, b, c, d, e, f, dt, g);
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
}

bool MT_GAMECALL step_vehicle_hook(std::uintptr_t mover, std::uintptr_t vehicle, std::uintptr_t input, float speed2, float dt) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const auto ours = g_vehicle.load(std::memory_order_acquire);
    const auto watched = g_watched.load(std::memory_order_acquire);
    const auto stepped_vehicle = (ours || watched) && mover && input ? *reinterpret_cast<const std::uintptr_t*>(mover + kStepEntity) & ~std::uintptr_t{15} : 0;
    if (stepped_vehicle && (stepped_vehicle == ours || stepped_vehicle == watched))
        for (int i = 0; i < kInputValues; ++i)
            g_inputs[i].store(field(input, kInputThrottle + 4u * static_cast<unsigned>(i)), std::memory_order_relaxed);
    const bool change = ours && stepped_vehicle == ours &&
        platform::now_ms() - g_limit_tick.load(std::memory_order_acquire) < kStaleMs;
    if (change) {
        const trans::DriveInput original{field(input, kInputThrottle), field(input, kInputBrake), field(input, kInputHandbrake)};
        const auto used = trans::apply_intent(original, {g_free_roll.load(std::memory_order_relaxed),
            g_reverse.load(std::memory_order_relaxed), g_brake.load(std::memory_order_relaxed),
            g_pedals_known.load(std::memory_order_relaxed), g_player_throttle.load(std::memory_order_relaxed),
            g_player_brake.load(std::memory_order_relaxed), g_keys.load(std::memory_order_relaxed),
            g_key_drive.load(std::memory_order_relaxed), g_hold.load(std::memory_order_relaxed),
            g_parked.load(std::memory_order_relaxed), g_pulled.load(std::memory_order_relaxed),
            g_own_button.load(std::memory_order_relaxed)});
        field(input, kInputThrottle) = used.throttle;
        field(input, kInputBrake) = used.brake;
        field(input, kInputHandbrake) = used.handbrake;
        g_throttle_used.store(used.throttle, std::memory_order_relaxed);
        g_brake_used.store(used.brake, std::memory_order_relaxed);
    }
    // The changed inputs stay: when this returns false the caller hands the same (stack) struct on to
    // the solver that really moves the car. Both callers fill it afresh every step.
    const bool result = g_step_original(mover, vehicle, input, speed2, dt);
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
    return result;
}

std::atomic<float> g_game_steer{}, g_game_assist{}, g_wheel_angle{};
std::atomic<int> g_steer_mode{};

void MT_GAMECALL steer_wheels_hook(std::uintptr_t simulation, float steer, float rear_steer, float assist, std::int32_t mode, std::uintptr_t velocities) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const auto straight = g_straight_vehicle.load(std::memory_order_acquire);
    const auto watched = g_watched.load(std::memory_order_acquire);
    const auto vehicle = (straight || watched) && simulation ? *reinterpret_cast<const std::uintptr_t*>(simulation + kSteeredVehicle) & ~std::uintptr_t{15} : 0;
    const bool ours = vehicle && (vehicle == straight || vehicle == watched);
    if (ours) {
        g_game_steer.store(steer, std::memory_order_relaxed);
        g_game_assist.store(assist, std::memory_order_relaxed);
        g_steer_mode.store(mode, std::memory_order_relaxed);
    }
    if (vehicle && vehicle == straight && platform::now_ms() - g_straight_tick.load(std::memory_order_acquire) < kStaleMs) {
        steer = g_straight_steer.load(std::memory_order_relaxed);
        rear_steer = assist = 0.0f;
        if (mode == 0) mode = 1;
    }
    g_steer_original(simulation, steer, rear_steer, assist, mode, velocities);
    if (ours) {
        const int count = integer(simulation, kSteeredCount);
        const auto wheels = *reinterpret_cast<const std::uintptr_t* const*>(simulation + kSteeredWheels);
        for (int i = 0; wheels && i < count && count <= kMostWheels; ++i) {
            if (!wheels[i] || !(*reinterpret_cast<const std::uint32_t*>(wheels[i] + kWheelFlags) & kWheelSteers)) continue;
            g_wheel_angle.store(field(wheels[i], kWheelAngle), std::memory_order_relaxed);
            break;
        }
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
}

std::atomic<float> g_wheels[kWheels][6]{}, g_drive[3]{};

// Engine speed the driven wheels really ask for, negative against the selected gear. The step's own value comes
// from the car's speed off the gas, which stays low while they spin.
float driven_rpm(std::uintptr_t gearbox) {
    float speed = 0.0f, share = 0.0f;
    for (const auto& wheel : g_wheels) {
        const float driven = wheel[0].load(std::memory_order_relaxed);
        if (!(driven > 0.0f)) continue;
        speed += driven * wheel[1].load(std::memory_order_relaxed);
        share += driven;
    }
    const float rpm = share > 0.0f ? speed / share * field(gearbox, kRatio) * kRpmPerRadian : 0.0f;
    return std::isfinite(rpm) ? rpm : 0.0f;
}

// Engine speed that driven wheels rolling at `speed` ask for with this ratio.
float rolling_rpm(float speed, float ratio) {
    for (const auto& wheel : g_wheels) {
        const float radius = wheel[2].load(std::memory_order_relaxed);
        if (wheel[0].load(std::memory_order_relaxed) > 0.0f && radius > 0.1f)
            return std::fabs(speed / radius * ratio) * kRpmPerRadian;
    }
    return 0.0f;
}

// Engine speed the road asks for with this ratio, whatever the wheels do.
constexpr float kCreepSpeed = 6.0f / 3.6f; // m/s, in first without gas: at idle many cars would do 8 to 10 km/h
float road_rpm(float ratio) { return rolling_rpm(g_forward.load(std::memory_order_relaxed), ratio); }

// Has the engine hold the driven wheels back off the gas. The drivetrain step has just given each wheel its share of the clutch's torque, times the
// ratio without its sign: the integrator, which runs after the brakes, puts that on. After the engine step it would be too late.
void brake_with_engine(std::uintptr_t vehicle, std::uintptr_t gearbox, float dt) {
    const auto engine = *reinterpret_cast<const std::uintptr_t*>(vehicle + kVehicleEngine);
    if (!engine) return;
    const float ratio = field(gearbox, kRatio);
    const bool coupled = *reinterpret_cast<const std::uint8_t*>(engine + kEngineOn) && field(gearbox, kClutchSmooth) >= 0.99f &&
        g_limit.load(std::memory_order_relaxed) >= 0.99f && g_pedals_known.load(std::memory_order_relaxed) &&
        !g_simulated.load(std::memory_order_relaxed) && !g_own_revs.load(std::memory_order_relaxed) && !g_open.load(std::memory_order_relaxed);
    const float torque = g_engine_braking.update({coupled, g_engine_brake.load(std::memory_order_relaxed),
        g_player_throttle.load(std::memory_order_relaxed), field(engine, kEngineSpeed) * kRpmPerRadian, field(engine, kEngineIdle) * kRpmPerRadian,
        field(engine, kEngineMax) * kRpmPerRadian, driven_rpm(gearbox), road_rpm(ratio), g_slide.load(std::memory_order_relaxed), dt}) * std::fabs(ratio);
    const int count = integer(vehicle, kTorqueCount);
    const bool acts = torque < 0.0f && std::isfinite(torque) && count > 0 && count <= kMostTorques;
    g_engine_brake_used.store(acts ? torque : 0.0f, std::memory_order_relaxed);
    if (!acts) return;
    for (int i = 0; i < count; ++i) {
        const auto entry = vehicle + kTorqueList + kTorqueSize * static_cast<unsigned>(i);
        if (const float share = field(entry, kTorqueShare); share > 0.0f) field(entry, kTorqueDrive) += torque * share;
    }
}

void MT_GAMECALL update_brakes_hook(std::uintptr_t step, float throttle, float brake, float a, float b, float c, float handbrake,
                        float d, float e, std::int32_t touching, std::uint32_t g, float dt) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const auto vehicle = step ? *reinterpret_cast<const std::uintptr_t*>(step + kStepVehicle) : 0;
    if (vehicle)
        if (const auto gearbox = *reinterpret_cast<const std::uintptr_t*>(vehicle + kVehicleGearbox); stepped(gearbox)) {
            g_touching.store(touching, std::memory_order_relaxed);
            brake_with_engine(vehicle, gearbox, dt);
        }
    g_brake_original(step, throttle, brake, a, b, c, handbrake, d, e, touching, g, dt);
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
}

// Only reads, for recordings.
void note_wheels(std::uintptr_t step, std::uintptr_t vehicle) {
    for (int i = 0; i < 3; ++i) g_drive[i].store(field(vehicle, 4u * static_cast<unsigned>(i)), std::memory_order_relaxed);
    const auto settings = *reinterpret_cast<const std::uintptr_t*>(step + kStepSettings);
    if (!settings) return;
    const int count = std::clamp(integer(settings, kWheelCount), 0, kWheels);
    for (int i = count; i < kWheels; ++i) // a bike has two: the others would be the last car's
        for (auto& value : g_wheels[i]) value.store(0.0f, std::memory_order_relaxed);
    for (int i = 0; i < count; ++i) {
        const auto at = 8u * static_cast<unsigned>(i);
        const auto wheel = *reinterpret_cast<const std::uintptr_t*>(settings + kWheelList + at);
        const auto state = *reinterpret_cast<const std::uintptr_t*>(vehicle + kWheelStates + at);
        if (!wheel || !state) continue;
        const auto profile = *reinterpret_cast<const std::uintptr_t*>(wheel + kWheelProfile);
        const int index = integer(vehicle, kTorqueIndex + 4u * static_cast<unsigned>(i));
        const bool known = index >= 0 && index < integer(vehicle, kTorqueCount) && index < kWheels;
        const auto torques = vehicle + kTorqueList + kTorqueSize * static_cast<unsigned>(known ? index : 0);
        const float values[]{profile ? field(profile, kProfileDriven) : -1.0f, field(state, kStateSpeed),
            field(wheel, kWheelRadius), known ? field(torques, kTorqueBrake) : 0.0f,
            known ? field(torques, kTorqueHandbrake) : 0.0f, known ? field(torques, kTorqueDrag) : 0.0f};
        for (int k = 0; k < 6; ++k) g_wheels[i][k].store(values[k], std::memory_order_relaxed);
    }
}

// Gets the driven wheels of a car that starts to roll out of the game's standstill, see trans::freed_wheel.
void free_wheels(std::uintptr_t step, std::uintptr_t vehicle) {
    const auto settings = *reinterpret_cast<const std::uintptr_t*>(step + kStepSettings);
    if (!settings) return;
    const float forward = g_forward.load(std::memory_order_relaxed);
    const int count = (std::min)(integer(settings, kWheelCount), kWheels);
    for (int i = 0; i < count; ++i) {
        const auto at = 8u * static_cast<unsigned>(i);
        const auto wheel = *reinterpret_cast<const std::uintptr_t*>(settings + kWheelList + at);
        const auto state = *reinterpret_cast<const std::uintptr_t*>(vehicle + kWheelStates + at);
        if (!wheel || !state || !(field(state, kProfileDriven) > 0.0f)) continue;
        auto& speed = field(state, kStateNextSpeed);
        speed = trans::freed_wheel(speed, forward, field(wheel, kWheelRadius));
    }
}

// The car stands with the clutch open, held or braked.
bool rests() {
    return g_open.load(std::memory_order_relaxed) && g_pedals_known.load(std::memory_order_relaxed) &&
        (g_hold.load(std::memory_order_relaxed) ||
         (g_player_brake.load(std::memory_order_relaxed) >= trans::kPedalReleased &&
          std::fabs(g_forward.load(std::memory_order_relaxed)) < trans::kStandstillSpeed));
}

void MT_GAMECALL step_engine_hook(std::uintptr_t step, float throttle, float brake, float handbrake, float dt) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const auto vehicle = step ? *reinterpret_cast<const std::uintptr_t*>(step + kStepVehicle) : 0;
    const auto gearbox = vehicle ? *reinterpret_cast<const std::uintptr_t*>(vehicle + kVehicleGearbox) : 0;
    const auto engine = vehicle ? *reinterpret_cast<const std::uintptr_t*>(vehicle + kVehicleEngine) : 0;
    const bool ours = stepped(gearbox);
    const bool resting = ours && rests();
    if (gearbox && gearbox == g_resting.load(std::memory_order_relaxed) && !resting) {
        if (engine && ours) field(engine, kEngineSpeed) = g_resting_speed; // before the clutch takes hold of it
        g_resting.store(0, std::memory_order_relaxed);
    }
    // The engine step expects an engagement of 0..1; above that is only for the clutch torque.
    const float grip = ours ? field(gearbox, kClutchSmooth) : 0.0f;
    if (grip > 1.0f) field(gearbox, kClutchSmooth) = 1.0f;
    g_engine_original(step, throttle, brake, handbrake, dt);
    if (grip > 1.0f) field(gearbox, kClutchSmooth) = grip;
    if (engine && ours) {
        note_wheels(step, vehicle);
        g_simulation.store(vehicle, std::memory_order_relaxed);
        g_simulation_gearbox.store(gearbox, std::memory_order_release);
        if (g_free_roll.load(std::memory_order_relaxed) && !g_hold.load(std::memory_order_relaxed) &&
            !g_parked.load(std::memory_order_relaxed) &&
            g_limit.load(std::memory_order_relaxed) < 0.05f && brake <= 0.0f && handbrake <= 0.0f)
            free_wheels(step, vehicle);
        auto& speed = field(engine, kEngineSpeed);
        const float idle = field(engine, kEngineIdle);
        const bool simulated = g_simulated.load(std::memory_order_relaxed);
        bool revs_free = false;
        // Below idle the engine is being started, which is the game's business.
        if (simulated) {
            // Never below idle here either: the clutch torque makes up for it.
            speed = (std::max)(g_simulated_rpm.load(std::memory_order_relaxed) / kRpmPerRadian, idle);
            g_free_rev.release();
        } else if (g_open.load(std::memory_order_relaxed) && g_pedals_known.load(std::memory_order_relaxed) &&
            *reinterpret_cast<const std::uint8_t*>(engine + kEngineOn) && speed >= idle * 0.95f) {
            speed = g_free_rev.update(speed, g_player_throttle.load(std::memory_order_relaxed), idle,
                field(engine, kEngineMax), dt,
                {g_rev_rise.load(std::memory_order_relaxed), g_rev_fall.load(std::memory_order_relaxed)});
            revs_free = true;
        } else {
            g_free_rev.release();
        }
        if (g_own_revs.load(std::memory_order_relaxed)) {
            if (!simulated && g_slip_speed >= 0.0f && !g_open.load(std::memory_order_relaxed)) {
                const float wheels = g_wheel.load(std::memory_order_relaxed) / kRpmPerRadian;
                speed = trans::held_back(speed, wheels, grip, field(gearbox, kPeakTorque),
                    g_engine_inertia.load(std::memory_order_relaxed), dt);
                speed = trans::limit_flare(g_slip_speed, speed, wheels, (field(engine, kEngineMax) - idle) * dt /
                    (std::max)(g_rev_rise.load(std::memory_order_relaxed), 0.05f));
                speed = trans::dragged_up(g_slip_speed, speed, wheels,
                    // The player's own throttle is not held back.
                    g_player_throttle.load(std::memory_order_relaxed) > trans::kPedalReleased ? 1.0f
                        : g_flywheel.load(std::memory_order_relaxed));
            }
            g_slip_speed = speed;
        } else {
            g_slip_speed = -1.0f;
        }
        if (resting && revs_free) {
            g_resting_speed = speed;
            speed = idle;
            g_resting.store(gearbox, std::memory_order_relaxed);
        } else {
            g_resting.store(0, std::memory_order_relaxed);
        }
        g_engine_throttle.store(field(engine, kEngineThrottle), std::memory_order_relaxed);
        g_engine_torque.store(field(engine, kEngineTorque), std::memory_order_relaxed);
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
}

float MT_GAMECALL match_speed_hook(std::uintptr_t gearbox, float wheel_speed) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const float speed = g_own_revs.load(std::memory_order_relaxed) && stepped(gearbox)
        ? kNoTargetSpeed : g_match_original(gearbox, wheel_speed);
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
    return speed;
}

// The vehicle whose sound this is, by handle; 0 if unknown.
std::uint32_t sound_vehicle(std::uintptr_t sound) {
    const auto settings = *reinterpret_cast<const std::uintptr_t*>(sound + kSoundSettings);
    const auto entity = settings ? *reinterpret_cast<const std::uintptr_t*>(settings + kSoundEntity) : 0;
    const auto vehicle = entity ? g_sound_owner(entity) : 0;
    return vehicle ? *reinterpret_cast<const std::uint32_t*>(vehicle + kEntityHandle) : 0;
}

void MT_GAMECALL sound_state_hook(std::uintptr_t sound, std::uintptr_t state) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    g_sound_original(sound, state);
    const float amount = g_coast_sound.load(std::memory_order_relaxed);
    const auto ours = g_vehicle_handle.load(std::memory_order_relaxed);
    if (ours && sound && state && stepped(g_gearbox.load(std::memory_order_acquire)) &&
        sound_vehicle(sound) == ours) {
        const auto now = platform::now_ms();
        const float dt = static_cast<float>(std::min<std::uint64_t>(now - g_coast_tick, 100)) / 1000.0f;
        g_coast_tick = now;
        const bool resting = g_resting.load(std::memory_order_relaxed) != 0;
        if (resting || g_simulated.load(std::memory_order_relaxed)) {
            const float idle = g_idle.load(std::memory_order_relaxed), max = g_max.load(std::memory_order_relaxed);
            if (max > idle) field(state, kSoundRevs) =
                std::clamp(((resting ? g_rpm : g_simulated_rpm).load(std::memory_order_relaxed) - idle) / (max - idle), 0.0f, 1.0f);
        }
        // Slipping or open, the revs move fast: heard exactly as they are, not smoothed.
        if (g_own_revs.load(std::memory_order_relaxed)) {
            *reinterpret_cast<std::uint8_t*>(sound + kSoundRevsFilter) |= kFilterSkip;
            *reinterpret_cast<std::uint8_t*>(sound + kSoundThrottleFilter) |= kFilterSkip;
        }
        const bool engine_on = *reinterpret_cast<const std::uint8_t*>(state + kSoundEngineOn) != 0;
        // Gas while the clutch comes in after a downshift is heard too; without it the engine is dragged along.
        const bool blip = g_downshifting.load(std::memory_order_relaxed) &&
            g_player_throttle.load(std::memory_order_relaxed) > trans::kPedalReleased;
        if (engine_on && (blip || g_open.load(std::memory_order_relaxed)) && g_pedals_known.load(std::memory_order_relaxed)) {
            field(state, kSoundThrottle) = field(state, kSoundThrottle2) = g_player_throttle.load(std::memory_order_relaxed);
            g_coast.reset();
        } else if (engine_on) {
            const float heard = g_coast.update(field(state, kSoundThrottle), field(state, kSoundRevs), amount, dt);
            field(state, kSoundThrottle) = field(state, kSoundThrottle2) = heard;
        } else {
            g_coast.reset();
        }
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
}

// The same in every forward gear, for shifts still to come.
void note_gears(std::uintptr_t gearbox) {
    for (int gear = 1; gear <= trans::kMaxGears; ++gear) {
        const float rpm = road_rpm(ratio_of(gearbox, gear));
        g_gear_rpm[gear].store(std::isfinite(rpm) ? rpm : 0.0f, std::memory_order_relaxed);
    }
}

// Runs for every simulated vehicle, possibly on several threads: no locks, no allocation.
void MT_GAMECALL update_clutch_hook(std::uintptr_t gearbox, float throttle, float brake, std::uint32_t handbrake,
                        float idle_speed, float max_speed, float engine_speed, float wheel_speed, float dt) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    game_state::physics_stepped();
    if (gearbox && gearbox == g_changed.load(std::memory_order_acquire)) {
        field(gearbox, kClutchTarget) = g_game_target.load(std::memory_order_relaxed);
        field(gearbox, kClutchRaw) = (std::min)(field(gearbox, kClutchRaw), 1.0f);
        g_changed.store(0, std::memory_order_release);
    }
    if (gearbox && gearbox == g_resting.load(std::memory_order_relaxed)) engine_speed = g_resting_speed;
    g_original(gearbox, throttle, brake, handbrake, idle_speed, max_speed, engine_speed, wheel_speed, dt);
    if (controlled(gearbox)) {
        const auto now = platform::now_ms();
        // The game has just written these fields itself, so they are safe to touch.
        const trans::ClutchState game{field(gearbox, kClutchRaw), field(gearbox, kClutchSmooth),
                                      field(gearbox, kClutchTarget)};
        const float limit = g_limit.load(std::memory_order_relaxed);
        const bool direct = g_direct.load(std::memory_order_relaxed);
        const int reverse = integer(gearbox, kReverseGear);
        int gear = integer(gearbox, kGear) - reverse; // 1 is first, 0 reverse
        // The game may know fewer gears than we have: several of ours would be one to it.
        const int own_gears = g_hold_reverse.load(std::memory_order_relaxed) ? 0 : g_own_gears.load(std::memory_order_acquire);
        if (own_gears > 0 && gear > 0) gear = g_hold_gear.load(std::memory_order_relaxed);
        if (g_slip_gearbox != gearbox || g_slip_gear != gear) { // another gear: the speeds differ again
            g_slip.release();
            g_launch.release();
            g_downshift.release();
            g_slide_engine.release();
            if (g_slip_gearbox != gearbox) g_locked_gear = 0;
            if (g_locked_gear > 0 && gear > g_locked_gear) g_upshift.arm();
            else g_upshift.disarm();
            g_slip_gearbox = gearbox;
            g_slip_gear = gear;
        }
        float engagement = limit;
        // Whichever is faster: braking can lock the wheels, and gas can spin them.
        const float driven = driven_rpm(gearbox);
        const float wheels = std::fabs(driven) > std::fabs(wheel_speed) * kRpmPerRadian ? driven : wheel_speed * kRpmPerRadian;
        const bool slipping = *reinterpret_cast<const std::uint8_t*>(gearbox + kClutchSlipping) != 0;
        // Restarted while rolling, with the clutch let out before the engine runs: it drags like a stalled one.
        const bool cranking = direct && std::fabs(wheels) >= idle_speed * kRpmPerRadian && !g_simulated.load(std::memory_order_relaxed) &&
            trans::barely_turns(engine_speed, idle_speed);
        const bool slips = direct && !cranking && g_slip_wanted.load(std::memory_order_relaxed);
        g_own_stall.store(slips && g_engine_target, std::memory_order_relaxed);
        trans::LaunchOutput launch;
        trans::DownshiftOutput down;
        trans::SlideOutput slide;
        if (slips && g_engine_target) { // they need the engine step to set the engine's speed
            const float throttle_now = g_pedals_known.load(std::memory_order_relaxed)
                ? g_player_throttle.load(std::memory_order_relaxed) : std::fabs(throttle);
            const bool assist = g_launch_assist.load(std::memory_order_relaxed);
            const bool crawler = gear > 1 && rolling_rpm(trans::kCrawlerSpeed, ratio_of(gearbox, 1)) > idle_speed * kRpmPerRadian;
            if (!g_downshift.locking()) launch = g_launch.update({limit, throttle_now, engine_speed * kRpmPerRadian,
                    std::fabs(wheels), idle_speed * kRpmPerRadian,
                    max_speed * kRpmPerRadian, g_engine_torque.load(std::memory_order_relaxed),
                    field(gearbox, kPeakTorque), dt, g_rolling_against.load(std::memory_order_relaxed),
                    road_rpm(field(gearbox, kRatio)), driven, trans::gear_mercy(gear, assist, crawler),
                    gear == 1 ? trans::creep_share(rolling_rpm(kCreepSpeed, field(gearbox, kRatio)), idle_speed * kRpmPerRadian) : 1.0f},
                {g_bite.load(std::memory_order_relaxed), g_engine_inertia.load(std::memory_order_relaxed),
                 g_stalling.load(std::memory_order_relaxed), assist,
                 g_launch_throttle.load(std::memory_order_relaxed), g_stall_lurch.load(std::memory_order_relaxed)});
            if (!launch.active && !launch.met && gear > 0 && gear < g_locked_gear) {
                down = g_downshift.update({limit, throttle_now, engine_speed * kRpmPerRadian, wheels,
                        idle_speed * kRpmPerRadian, max_speed * kRpmPerRadian, dt, road_rpm(field(gearbox, kRatio)), std::fabs(driven)},
                    {g_bite.load(std::memory_order_relaxed), g_downshift_time.load(std::memory_order_relaxed),
                     g_flywheel.load(std::memory_order_relaxed),
                     {g_rev_rise.load(std::memory_order_relaxed), g_rev_fall.load(std::memory_order_relaxed)},
                     g_stalling.load(std::memory_order_relaxed)});
            } else {
                g_downshift.release();
            }
            if (!launch.active && !down.active) {
                const bool braking = brake > trans::kPedalReleased ||
                    g_player_brake.load(std::memory_order_relaxed) > trans::kPedalReleased ||
                    g_pulled.load(std::memory_order_relaxed) || g_parked.load(std::memory_order_relaxed);
                slide = g_slide_engine.update({g_slide.load(std::memory_order_relaxed),
                    g_drift_momentum.load(std::memory_order_relaxed), limit, throttle_now,
                    g_engine_throttle.load(std::memory_order_relaxed), braking,
                    g_slip.joined() && gear > 0, engine_speed * kRpmPerRadian, driven,
                    road_rpm(field(gearbox, kRatio)), max_speed * kRpmPerRadian, dt});
            } else {
                g_slide_engine.release();
            }
        } else {
            g_launch.release();
            g_downshift.release();
            g_slide_engine.release();
            g_upshift.disarm();
        }
        std::optional<float> miss;
        if (down.judged) miss = down.miss;
        else if (slips && !launch.active)
            miss = g_upshift.update(limit, g_bite.load(std::memory_order_relaxed), engine_speed * kRpmPerRadian, wheels,
                idle_speed * kRpmPerRadian);
        if (miss) {
            g_shift_miss.store(*miss, std::memory_order_relaxed);
            g_shift_up.store(!down.judged, std::memory_order_relaxed);
            g_shifts.fetch_add(1, std::memory_order_release);
        }
        if (down.money_shift) g_money_shifts.fetch_add(1, std::memory_order_release);
        note_gears(gearbox);
        const bool simulated = launch.active || down.active || slide.active;
        g_slide_hold.store(slide.active, std::memory_order_relaxed);
        g_slipping.store(slipping, std::memory_order_relaxed);
        g_downshifting.store(down.active, std::memory_order_relaxed);
        g_simulated_rpm.store(down.active ? down.rpm : slide.active ? slide.rpm : launch.rpm, std::memory_order_relaxed);
        g_rest_rpm.store(launch.active ? launch.rest_rpm : idle_speed * kRpmPerRadian, std::memory_order_relaxed);
        g_simulated.store(simulated, std::memory_order_relaxed);
        g_died.store(launch.died || down.died, std::memory_order_relaxed);
        if (launch.active) {
            g_slip.release();
            engagement = launch.engagement;
            // The game compares the engine with the wheels' speed without its sign. Rolling against the gear it can take
            // the two for matched, and a stuck clutch only passes the engine's own torque: see the slide below.
            if (g_rolling_against.load(std::memory_order_relaxed) &&
                std::fabs(launch.rpm - driven) > kDifferentSpeeds * max_speed * kRpmPerRadian)
                *reinterpret_cast<std::uint8_t*>(gearbox + kClutchSlipping) = 1;
        } else if (down.active) {
            g_slip.release();
            engagement = down.engagement;
            // Or the locked wheels would no longer be held once they turn with the engine, as in a slide below.
            if (g_downshift.locking()) *reinterpret_cast<std::uint8_t*>(gearbox + kClutchSlipping) = 1;
        } else if (slide.active) {
            engagement = slide.engagement;
            // A stuck clutch only passes the engine's own torque, whatever its engagement. Right after this the
            // game checks the flag itself: it stays set while the two speeds differ.
            *reinterpret_cast<std::uint8_t*>(gearbox + kClutchSlipping) = 1;
        } else if (slips) {
            if (launch.met || down.met || slide.ended) g_slip.meet();
            const float ratio = field(gearbox, kRatio), road = gear > 0 ? road_rpm(ratio) : -1.0f;
            const float gas = g_pedals_known.load(std::memory_order_relaxed) ? g_player_throttle.load(std::memory_order_relaxed) : std::fabs(throttle);
            const float spin = gear > 0 ? trans::low_speed_spin(idle_speed * kRpmPerRadian, max_speed * kRpmPerRadian, gas,
                engine_speed * kRpmPerRadian, road) : 0.0f;
            engagement = g_slip.update({limit, engine_speed * kRpmPerRadian, wheels,
                                        max_speed * kRpmPerRadian, dt, !slipping, slipping, road, g_slide.load(std::memory_order_relaxed),
                                        spin, rolling_rpm(g_travel.load(std::memory_order_relaxed), ratio)},
                {g_bite.load(std::memory_order_relaxed), g_sync_time.load(std::memory_order_relaxed)});
        } else if (cranking) {
            g_slip.release();
            engagement = trans::dead_engine_clutch(limit);
        } else {
            g_slip.lock();
        }
        if (trans::gear_taken(g_slip.joined(), slips && !simulated, limit, wheels, max_speed * kRpmPerRadian)) g_locked_gear = gear;
        g_own_revs.store(slide.active || !g_slip.locked(), std::memory_order_relaxed); // runs before the rev matching in each step
        auto used = direct ? trans::direct_clutch(game, engagement) : trans::limit_clutch(game, limit);
        if (direct && engagement > 1.0f) used = {engagement, engagement, engagement}; // slipping, see SlipClutch
        g_open.store(direct && !simulated && used.smooth <= 0.0f, std::memory_order_relaxed);
        if (direct || limit < 0.999f) {
            g_game_target.store(game.target, std::memory_order_relaxed);
            g_changed.store(gearbox, std::memory_order_release);
            field(gearbox, kClutchRaw) = used.raw;
            field(gearbox, kClutchSmooth) = used.smooth;
            field(gearbox, kClutchTarget) = used.target;
        }
        g_rpm.store(simulated ? g_simulated_rpm.load(std::memory_order_relaxed) : engine_speed * kRpmPerRadian, std::memory_order_relaxed);
        g_idle.store(idle_speed * kRpmPerRadian, std::memory_order_relaxed);
        g_max.store(max_speed * kRpmPerRadian, std::memory_order_relaxed);
        g_wheel.store(wheels, std::memory_order_relaxed);
        g_game_clutch.store(game.smooth, std::memory_order_relaxed);
        g_clutch.store(used.smooth, std::memory_order_relaxed);
        g_peak_torque.store(field(gearbox, kPeakTorque), std::memory_order_relaxed);
        g_type.store(*reinterpret_cast<const int*>(gearbox + kClutchType), std::memory_order_relaxed);
        const int game_gears = trans::forward_gears(integer(gearbox, kGearCount), reverse);
        const int own = g_own_gears.load(std::memory_order_acquire);
        g_top_gear.store(own > 0 ? own : game_gears, std::memory_order_relaxed);
        const auto* ratios = *reinterpret_cast<const float* const*>(gearbox + kRatios);
        const bool boxed = ratios && game_gears > 0;
        const float final_drive = field(gearbox, kFinalDrive);
        g_game_gears.store(game_gears, std::memory_order_relaxed);
        g_game_first.store(boxed ? ratios[trans::gear_index(1, reverse)] * final_drive : 0.0f, std::memory_order_relaxed);
        g_game_top.store(boxed ? ratios[trans::gear_index(game_gears, reverse)] * final_drive : 0.0f, std::memory_order_relaxed);
        g_reverse_index.store(reverse, std::memory_order_relaxed);
        g_steps.fetch_add(1, std::memory_order_relaxed);
        g_seen.store(gearbox, std::memory_order_relaxed);
        g_seen_tick.store(now, std::memory_order_release);
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
}

// The stepped shift logic, through the wrapper's jump.
std::uintptr_t find_gear_logic(const memory::Image& image) {
    const auto wrapper = memory::find_unique(image, kUpdateGearPattern);
    std::uint8_t opcode{};
    std::int32_t relative{};
    if (!wrapper || !memory::read(wrapper + kGearJump, opcode) || opcode != 0xE9 ||
        !memory::read(wrapper + kGearJump + 1, relative)) return 0;
    const auto address = wrapper + kGearJump + 5 + static_cast<std::intptr_t>(relative);
    std::uint32_t code{};
    return memory::read(address, code) && code == 0x56415741 ? address : 0; // push r15; push r14
}

std::uintptr_t find_sound_state(const memory::Image& image) {
    const auto address = memory::find_unique(image, kSoundStatePattern);
    std::int32_t relative{};
    if (!address || !memory::read(address + kSoundOwnerCall + 1, relative)) return 0;
    const auto owner = address + kSoundOwnerCall + 5 + static_cast<std::intptr_t>(relative);
    if (owner < image.text_start || owner >= image.text_end) return 0;
    g_sound_owner = reinterpret_cast<SoundOwner>(owner);
    return address;
}

// All but the clutch, whose steps also tell when the game is paused.
void** const kDrivingHooks[]{&g_sound_target, &g_match_target, &g_engine_target, &g_gear_target, &g_step_target, &g_brake_target, &g_steer_target};

} // namespace

bool installed() noexcept { return g_target != nullptr; }
bool steering_installed() noexcept { return g_steer_target != nullptr; }
bool drive_input_installed() noexcept { return g_step_target != nullptr; }

bool install(const memory::Image& image) {
    if (g_target) return true;
    const auto address = memory::find_unique(image, kUpdateClutchPattern);
    if (!address) {
        mtlog::write("Clutch hook: the game's clutch code is not as expected (other game build?). Not installed.");
        return false;
    }
    g_target = hooks::install("Clutch", address, &update_clutch_hook, &g_original);
    if (!g_target) return false;

    // Optional: without these the game still shifts, or parks the car on hills, by itself.
    g_gear_target = hooks::install("Automatic shift", find_gear_logic(image), &update_gear_hook, &g_gear_original);
    g_step_target = hooks::install("Drive input", memory::find_unique(image, kStepVehiclePattern), &step_vehicle_hook, &g_step_original);
    g_brake_target = hooks::install("Brake", memory::find_unique(image, kUpdateBrakesPattern), &update_brakes_hook, &g_brake_original);
    g_steer_target = hooks::install("Steering", memory::find_unique(image, kSteerWheelsPattern), &steer_wheels_hook, &g_steer_original);
    g_engine_target = hooks::install("Engine step", memory::find_unique(image, kStepEnginePattern), &step_engine_hook, &g_engine_original);
    g_match_target = hooks::install("Rev match", memory::find_unique(image, kMatchSpeedPattern), &match_speed_hook, &g_match_original);
    g_sound_target = hooks::install("Engine sound", find_sound_state(image), &sound_state_hook, &g_sound_original);
    mtlog::writef("The clutch code is at RVA 0x%llX.", static_cast<unsigned long long>(address - image.base));
    return hooks::queue(g_target, true);
}

bool set_driving(bool on) {
    bool ok = true;
    for (void** const hook : kDrivingHooks) ok = hooks::queue(*hook, on) && ok;
    if (!on) g_resting.store(0, std::memory_order_relaxed); // the engine step cannot take it back any more
    return ok;
}

void drop_driving() {
    // The code of a hook stays until the mod is unloaded: a physics thread may be inside.
    for (void** const hook : kDrivingHooks) if (hooks::disable(*hook)) *hook = nullptr;
}

std::string missing(const memory::Image& image) {
    std::string names;
    const auto check = [&names](const char* name, std::uintptr_t address) {
        if (!address) names += (names.empty() ? "" : ", ") + std::string(name);
    };
    check("clutch", memory::find_unique(image, kUpdateClutchPattern));
    check("automatic shift", find_gear_logic(image));
    check("drive input", memory::find_unique(image, kStepVehiclePattern));
    check("brake", memory::find_unique(image, kUpdateBrakesPattern));
    check("steering", memory::find_unique(image, kSteerWheelsPattern));
    check("engine step", memory::find_unique(image, kStepEnginePattern));
    check("rev match", memory::find_unique(image, kMatchSpeedPattern));
    check("engine sound", find_sound_state(image));
    return names;
}

bool uninstall() {
    set_control({});
    set_steering(0, 0.0f);
    if (!g_target) return true;
    void** const all[]{&g_sound_target, &g_match_target, &g_engine_target, &g_gear_target, &g_step_target, &g_brake_target, &g_steer_target, &g_target};
    for (void** const hook : all) hooks::queue(*hook, false);
    hooks::apply();
    for (void** const hook : all) { // those that did not go with the others
        if (hooks::disable(*hook)) continue;
        mtlog::write("Clutch hook: could not be disabled; staying loaded.");
        return false;
    }
    // A physics thread may still be inside the hook: wait until it has been idle a while.
    int idle = 0;
    for (int i = 0; i < 500 && idle < 10; ++i) {
        idle = g_in_flight.load(std::memory_order_acquire) == 0 ? idle + 1 : 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (idle < 10) {
        mtlog::write("Clutch hook: still in use; staying loaded.");
        return false;
    }
    for (void** const hook : all) {
        hooks::remove(*hook);
        *hook = nullptr;
    }
    mtlog::write("Clutch hook removed.");
    return true;
}

void set_control(const Control& control) noexcept {
    g_limit.store(control.engagement, std::memory_order_relaxed);
    g_direct.store(control.direct_clutch, std::memory_order_relaxed);
    g_slip_wanted.store(control.slip_clutch, std::memory_order_relaxed);
    g_bite.store(control.clutch_bite, std::memory_order_relaxed);
    g_sync_time.store(control.clutch_sync_time, std::memory_order_relaxed);
    g_stalling.store(control.stalling, std::memory_order_relaxed);
    g_launch_assist.store(control.launch_assist, std::memory_order_relaxed);
    g_launch_throttle.store(control.launch_throttle, std::memory_order_relaxed);
    g_slide.store(control.slide, std::memory_order_relaxed);
    g_drift_momentum.store(control.drift_momentum, std::memory_order_relaxed);
    g_forward.store(control.forward, std::memory_order_relaxed);
    g_travel.store(control.travel, std::memory_order_relaxed);
    g_engine_inertia.store(control.engine_inertia, std::memory_order_relaxed);
    g_stall_lurch.store(control.stall_lurch, std::memory_order_relaxed);
    g_rolling_against.store(control.rolling_against, std::memory_order_relaxed);
    g_coast_sound.store(control.coast_sound, std::memory_order_relaxed);
    g_engine_brake.store(control.engine_brake, std::memory_order_relaxed);
    g_rev_rise.store(control.rev_rise_time, std::memory_order_relaxed);
    g_rev_fall.store(control.rev_fall_time, std::memory_order_relaxed);
    g_flywheel.store(control.flywheel, std::memory_order_relaxed);
    g_downshift_time.store(control.downshift_time, std::memory_order_relaxed);
    std::uint32_t handle{};
    if (control.component && control.vehicle) memory::read(control.vehicle + kEntityHandle, handle);
    g_vehicle_handle.store(handle, std::memory_order_relaxed);
    g_hold_reverse.store(control.hold_reverse, std::memory_order_relaxed);
    g_hold_gear.store(control.hold_gear, std::memory_order_relaxed);
    const bool fits = control.hold_reverse || (control.hold_gear > 0 && control.hold_gear <= control.gears.count);
    const int own = control.component && fits ? control.gears.count : 0;
    if (own == 0) g_own_gears.store(0, std::memory_order_release);
    for (int i = 1; i <= own; ++i) g_own_ratios[i].store(control.gears.ratio[i], std::memory_order_relaxed);
    if (own > 0) g_own_gears.store(own, std::memory_order_release);
    g_free_roll.store(control.free_roll, std::memory_order_relaxed);
    g_hold.store(control.hold, std::memory_order_relaxed);
    g_parked.store(control.parked, std::memory_order_relaxed);
    g_pulled.store(control.pulled, std::memory_order_relaxed);
    g_own_button.store(control.own_button, std::memory_order_relaxed);
    g_pedals_known.store(control.pedals_known, std::memory_order_relaxed);
    g_player_throttle.store(control.player_throttle, std::memory_order_relaxed);
    g_player_brake.store(control.player_brake, std::memory_order_relaxed);
    g_keys.store(control.keys, std::memory_order_relaxed);
    g_key_drive.store(control.key_drive, std::memory_order_relaxed);
    g_reverse.store(control.reverse, std::memory_order_relaxed);
    g_vehicle.store(control.component ? control.vehicle : 0, std::memory_order_release);
    g_brake.store(control.brake, std::memory_order_relaxed);
    g_limit_tick.store(platform::now_ms(), std::memory_order_release);
    const auto gearbox = control.component ? control.component + kGearboxOffset : 0;
    // The address may be used again by another vehicle.
    if (g_gearbox.exchange(gearbox, std::memory_order_acq_rel) != gearbox) g_seen.store(0, std::memory_order_relaxed);
}

void keep_control() noexcept { g_limit_tick.store(platform::now_ms(), std::memory_order_release); }

void watch_inputs(std::uintptr_t vehicle) noexcept {
    if (g_watched.exchange(vehicle, std::memory_order_acq_rel) == vehicle) return;
    for (auto& value : g_inputs) value.store(0.0f, std::memory_order_relaxed); // the last car's
}

void set_steering(std::uintptr_t vehicle, float steer) noexcept {
    g_straight_steer.store(steer, std::memory_order_relaxed);
    g_straight_tick.store(platform::now_ms(), std::memory_order_release);
    g_straight_vehicle.store(vehicle, std::memory_order_release);
}

Steering steering() noexcept {
    return {g_game_steer.load(std::memory_order_relaxed), g_game_assist.load(std::memory_order_relaxed),
        g_steer_mode.load(std::memory_order_relaxed), g_wheel_angle.load(std::memory_order_relaxed)};
}

GameInputs game_inputs() noexcept {
    const auto at = [](std::uintptr_t offset) { return g_inputs[(offset - kInputThrottle) / 4].load(std::memory_order_relaxed); };
    return {at(kInputThrottle), at(kInputBrake), at(kInputHandbrake), at(kInputSteer), at(kInputStick)};
}

Peek peek(std::uintptr_t component) noexcept {
    Peek p;
    if (!component) return p;
    memory::read(component + kGearboxOffset + kGear, p.gear);
    memory::read(component + kGearboxOffset + kClutchSmooth, p.clutch);
    memory::read(component + kGearboxOffset + kLastThrottle, p.throttle);
    return p;
}

std::uintptr_t simulation() noexcept {
    const auto gearbox = g_gearbox.load(std::memory_order_acquire);
    return gearbox && g_simulation_gearbox.load(std::memory_order_acquire) == gearbox ? g_simulation.load(std::memory_order_relaxed) : 0;
}

Engine engine() noexcept {
    Engine e;
    const auto gearbox = g_gearbox.load(std::memory_order_acquire);
    e.live = g_target && gearbox && g_seen.load(std::memory_order_relaxed) == gearbox &&
        platform::now_ms() - g_seen_tick.load(std::memory_order_acquire) < kStaleMs;
    e.steps = g_steps.load(std::memory_order_relaxed);
    if (!e.live) return e;
    e.free_revs = g_engine_target && g_open.load(std::memory_order_relaxed) && g_pedals_known.load(std::memory_order_relaxed);
    e.simulated = g_simulated.load(std::memory_order_relaxed);
    e.downshift = g_downshifting.load(std::memory_order_relaxed);
    e.shifts = g_shifts.load(std::memory_order_acquire);
    e.shift_miss = g_shift_miss.load(std::memory_order_relaxed);
    e.shift_up = g_shift_up.load(std::memory_order_relaxed);
    e.money_shifts = g_money_shifts.load(std::memory_order_acquire);
    for (int i = 1; i <= trans::kMaxGears; ++i) e.gear_rpm[i] = g_gear_rpm[i].load(std::memory_order_relaxed);
    e.slide_hold = g_slide_hold.load(std::memory_order_relaxed);
    e.slipping = g_slipping.load(std::memory_order_relaxed);
    e.died = g_died.load(std::memory_order_relaxed);
    e.own_stall = g_own_stall.load(std::memory_order_relaxed);
    e.rpm = g_rpm.load(std::memory_order_relaxed);
    e.idle_rpm = g_idle.load(std::memory_order_relaxed);
    e.rest_rpm = g_rest_rpm.load(std::memory_order_relaxed);
    e.max_rpm = g_max.load(std::memory_order_relaxed);
    e.wheel_rpm = g_wheel.load(std::memory_order_relaxed);
    e.clutch = g_clutch.load(std::memory_order_relaxed);
    e.game_clutch = g_game_clutch.load(std::memory_order_relaxed);
    e.throttle = g_engine_throttle.load(std::memory_order_relaxed);
    e.torque = g_engine_torque.load(std::memory_order_relaxed);
    e.peak_torque = g_peak_torque.load(std::memory_order_relaxed);
    e.top_gear = g_top_gear.load(std::memory_order_relaxed);
    e.game_gears = g_game_gears.load(std::memory_order_relaxed);
    e.game_first = g_game_first.load(std::memory_order_relaxed);
    e.game_top = g_game_top.load(std::memory_order_relaxed);
    e.reverse_index = g_reverse_index.load(std::memory_order_relaxed);
    for (int i = 0; i < kInputValues; ++i) e.inputs[i] = g_inputs[i].load(std::memory_order_relaxed);
    e.engine_brake = g_engine_brake_used.load(std::memory_order_relaxed);
    e.brake = g_brake_used.load(std::memory_order_relaxed);
    e.touching = g_touching.load(std::memory_order_relaxed);
    e.sim_throttle = g_throttle_used.load(std::memory_order_relaxed);
    e.clutch_type = g_type.load(std::memory_order_relaxed);
    for (int i = 0; i < kWheels; ++i) {
        const auto& w = g_wheels[i];
        e.wheels[i] = {w[0].load(std::memory_order_relaxed), w[1].load(std::memory_order_relaxed),
            w[2].load(std::memory_order_relaxed), w[3].load(std::memory_order_relaxed), w[4].load(std::memory_order_relaxed),
            w[5].load(std::memory_order_relaxed)};
    }
    for (int i = 0; i < 3; ++i) e.drive[i] = g_drive[i].load(std::memory_order_relaxed);
    return e;
}

} // namespace physics_hook
