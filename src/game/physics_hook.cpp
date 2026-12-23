#include "game/physics_hook.hpp"

#include "core/log.hpp"
#include "trans/clutch.hpp"
#include "trans/drive_input.hpp"
#include "trans/gear_hold.hpp"

#include <Windows.h>
#include <MinHook.h>

#include <atomic>

namespace physics_hook {
namespace {

// Clutch engagement update, Scarlett 1.0.2.1 (RVA 0x519D530). The whole prologue, so that
// other builds, where the arguments may differ, are refused.
constexpr const char* kUpdateClutchPattern =
    "41 57 41 56 41 54 56 57 55 53 48 81 EC C0 00 00 00 C5 78 29 BC 24 B0 00 00 00 "
    "C5 78 29 B4 24 A0 00 00 00 C5 78 29 AC 24 90 00 00 00 C5 78 29 A4 24 80 00 00 00 "
    "C5 78 29 5C 24 70 C5 78 29 54 24 60 C5 78 29 4C 24 50 C5 78 29 44 24 40 "
    "C5 F8 29 7C 24 30 C5 F8 29 74 24 20 48 89 CE";

// Automatic shifting, Scarlett 1.0.2.1 (RVA 0x51998F0): a wrapper that runs the CVT, or jumps to
// the stepped logic (0x5199C60). The latter is hooked: MinHook cannot decode the wrapper. Shifts of the player's car are left out while the manual box holds a gear.
constexpr const char* kUpdateGearPattern =
    "56 48 83 EC 70 C5 78 29 4C 24 60 C5 78 29 44 24 50 C5 F8 29 7C 24 40 C5 F8 29 74 24 30 "
    "C5 7A 10 84 24 B0 00 00 00 80 B9 F0 00 00 00 01 74 2B 80 B9 F5 00 00 00 01 74 75";

constexpr std::uintptr_t kGearJump = 0x55; // `jmp` to the stepped logic, in the wrapper

// Vehicle simulation step, Scarlett 1.0.2.1 (RVA 0x518D020). It gets the driver's inputs, which
// the wheels, brakes, engine and gearbox all read afterwards.
constexpr const char* kStepVehiclePattern =
    "41 57 41 56 41 54 56 57 55 53 48 83 EC 60 C5 78 29 44 24 50 C5 F8 29 7C 24 40 "
    "C5 F8 29 74 24 30 48 8B 59 08 C5 F8 28 F3";
constexpr std::uintptr_t kStepEntity = 0x08;                       // low 4 bits are flags
constexpr std::uintptr_t kInputThrottle = 0x10, kInputBrake = 0x14, kInputHandbrake = 0x1C; // the first of kInputValues floats

// Wheel brakes, Scarlett 1.0.2.1 (RVA 0x5192470). Cars always get a brake of 0.1 g there, more than
// most hills pull; a nonzero `special` argument leaves it out.
constexpr const char* kUpdateBrakesPattern =
    "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC 58 01 00 00 C5 78 29 BC 24 40 01 00 00 "
    "C5 78 29 B4 24 30 01 00 00 C5 78 29 AC 24 20 01 00 00 C5 78 29 A4 24 10 01 00 00 "
    "C5 78 29 9C 24 00 01 00 00 C5 78 29 94 24 F0 00 00 00 C5 78 29 8C 24 E0 00 00 00 "
    "C5 78 29 84 24 D0 00 00 00 C5 F8 29 BC 24 C0 00 00 00 C5 F8 29 B4 24 B0 00 00 00 48 8B 41 08";
constexpr std::uintptr_t kStepVehicle = 0x10, kVehicleGearbox = 0x2A8;
constexpr float kRollingResistance = 0.015f; // what is left of it: a car's tyres on tarmac

// The gearbox starts 0x10 into the drivetrain component.
constexpr std::uintptr_t kGearboxOffset = 0x10;
constexpr std::uintptr_t kClutchType = 0x50, kClutchRaw = 0x54, kClutchSmooth = 0x58, kClutchTarget = 0x60;
constexpr std::uintptr_t kRatios = 0x28, kFinalDrive = 0x78, kRatio = 0x84, kUpshiftTimer = 0xA0,
    kDownshiftTimer = 0xA4, kShiftTimer = 0xAC, kLastThrottle = 0xC0, kGear = 0xC4, kNextGear = 0xCC,
    kGearCount = 0xD4, kReverseGear = 0xE4;
constexpr float kRpmPerRadian = 9.5493f;
constexpr ULONGLONG kStaleMs = 500;

using UpdateClutch = void (*)(std::uintptr_t gearbox, float throttle, float brake, std::uint32_t handbrake,
                              float idle_speed, float max_speed, float engine_speed, float wheel_speed, float dt);

using UpdateGear = void (*)(std::uintptr_t gearbox, float throttle, float idle_speed, float max_speed,
                            float engine_speed, std::uint32_t flag, float a, float b, float c, float d,
                            float e, float f, float dt, float g);

using StepVehicle = bool (*)(std::uintptr_t mover, std::uintptr_t vehicle, std::uintptr_t input, float speed2, float dt);

using UpdateBrakes = void (*)(std::uintptr_t step, float throttle, float brake, float a, float b, float c,
                              float handbrake, float d, float e, std::int32_t special, std::uint32_t g, float dt);

void* g_brake_target{};
UpdateBrakes g_brake_original{};
void* g_step_target{};
StepVehicle g_step_original{};
void* g_gear_target{};
UpdateGear g_gear_original{};
void* g_target{};
UpdateClutch g_original{};
std::atomic<std::uint32_t> g_in_flight{};

// Written by the tick.
std::atomic<std::uintptr_t> g_gearbox{};
std::atomic<float> g_limit{1.0f};
std::atomic<bool> g_direct{};
std::atomic<int> g_hold_gear{};
std::atomic<bool> g_hold_reverse{};
std::atomic<bool> g_free_roll{}, g_reverse{}, g_pedals_known{};
std::atomic<float> g_player_throttle{}, g_player_brake{};
std::atomic<std::uintptr_t> g_vehicle{};
std::atomic<float> g_brake{};
std::atomic<ULONGLONG> g_limit_tick{};

// Written by the physics step.
std::atomic<float> g_rpm{}, g_idle{}, g_max{}, g_wheel{}, g_clutch{}, g_game_clutch{};
std::atomic<int> g_type{}, g_top_gear{};
std::atomic<float> g_brake_used{};
std::atomic<float> g_inputs[kInputValues]{};
std::atomic<std::uint32_t> g_steps{};
std::atomic<std::uintptr_t> g_seen{};
std::atomic<ULONGLONG> g_seen_tick{};

// The game keeps its clutch target between steps and does not always decide it anew. It gets its
// own value back before each step, or a car left with the clutch pressed could stay disengaged.
std::atomic<std::uintptr_t> g_changed{}; // gearbox whose target holds our value
std::atomic<float> g_game_target{1.0f};

float& field(std::uintptr_t gearbox, std::uintptr_t offset) { return *reinterpret_cast<float*>(gearbox + offset); }

int& integer(std::uintptr_t gearbox, std::uintptr_t offset) { return *reinterpret_cast<int*>(gearbox + offset); }

// The tick controls this gearbox and is still running.
bool controlled(std::uintptr_t gearbox) {
    return gearbox && gearbox == g_gearbox.load(std::memory_order_acquire) &&
        GetTickCount64() - g_limit_tick.load(std::memory_order_acquire) < kStaleMs;
}

// Selects the held gear the way the game's own shift does. False when the game must do it: the
// car changes between forward and reverse (the game passes through a zero ratio there, which it divides by unless it does it itself).
bool hold_gear(std::uintptr_t gearbox, float throttle) {
    const int reverse = integer(gearbox, kReverseGear);
    const bool backwards = g_hold_reverse.load(std::memory_order_relaxed);
    const int gear = backwards ? reverse : g_hold_gear.load(std::memory_order_relaxed);
    const auto* ratios = *reinterpret_cast<const float* const*>(gearbox + kRatios);
    if (!ratios || reverse < 0 || gear < 0 || gear >= integer(gearbox, kGearCount) || (!backwards && gear <= reverse)) return false;
    const float ratio = ratios[gear] * field(gearbox, kFinalDrive);
    if (backwards ? !(ratio < 0.0f) : !(ratio > 0.0f)) return false;
    integer(gearbox, kGear) = gear;
    integer(gearbox, kNextGear) = gear;
    field(gearbox, kRatio) = trans::next_ratio(field(gearbox, kRatio), ratio);
    field(gearbox, kLastThrottle) = throttle;
    field(gearbox, kUpshiftTimer) = field(gearbox, kDownshiftTimer) = field(gearbox, kShiftTimer) = 0.0f;
    return true;
}

void update_gear_hook(std::uintptr_t gearbox, float throttle, float idle_speed, float max_speed, float engine_speed,
                      std::uint32_t flag, float a, float b, float c, float d, float e, float f, float dt, float g) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    if (!controlled(gearbox) || !hold_gear(gearbox, throttle))
        g_gear_original(gearbox, throttle, idle_speed, max_speed, engine_speed, flag, a, b, c, d, e, f, dt, g);
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
}

bool step_vehicle_hook(std::uintptr_t mover, std::uintptr_t vehicle, std::uintptr_t input, float speed2, float dt) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const auto ours = g_vehicle.load(std::memory_order_acquire);
    const bool change = ours && mover && input &&
        (*reinterpret_cast<const std::uintptr_t*>(mover + kStepEntity) & ~std::uintptr_t{15}) == ours &&
        GetTickCount64() - g_limit_tick.load(std::memory_order_acquire) < kStaleMs;
    if (change) {
        const trans::DriveInput original{field(input, kInputThrottle), field(input, kInputBrake), field(input, kInputHandbrake)};
        for (int i = 0; i < kInputValues; ++i)
            g_inputs[i].store(field(input, kInputThrottle + 4u * static_cast<unsigned>(i)), std::memory_order_relaxed);
        const auto used = trans::apply_intent(original, {g_free_roll.load(std::memory_order_relaxed),
            g_reverse.load(std::memory_order_relaxed), g_brake.load(std::memory_order_relaxed),
            g_pedals_known.load(std::memory_order_relaxed), g_player_throttle.load(std::memory_order_relaxed),
            g_player_brake.load(std::memory_order_relaxed)});
        field(input, kInputThrottle) = used.throttle;
        field(input, kInputBrake) = used.brake;
        field(input, kInputHandbrake) = used.handbrake;
        g_brake_used.store(used.brake, std::memory_order_relaxed);
    }
    // The changed inputs stay: when this returns false the caller hands the same (stack) struct on to
    // the solver that really moves the car. Both callers fill it afresh every step.
    const bool result = g_step_original(mover, vehicle, input, speed2, dt);
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
    return result;
}

void update_brakes_hook(std::uintptr_t step, float throttle, float brake, float a, float b, float c, float handbrake,
                        float d, float e, std::int32_t special, std::uint32_t g, float dt) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const auto vehicle = step ? *reinterpret_cast<const std::uintptr_t*>(step + kStepVehicle) : 0;
    // Only while nothing drives the wheels: in gear the car keeps the game's rolling drag.
    if (vehicle && controlled(*reinterpret_cast<const std::uintptr_t*>(vehicle + kVehicleGearbox)) &&
        g_free_roll.load(std::memory_order_relaxed) && g_limit.load(std::memory_order_relaxed) < 0.5f && special == 0) {
        special = 1;
        if (brake < kRollingResistance) brake = kRollingResistance;
    }
    g_brake_original(step, throttle, brake, a, b, c, handbrake, d, e, special, g, dt);
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
}

// Runs for every simulated vehicle, possibly on several threads: no locks, no allocation.
void update_clutch_hook(std::uintptr_t gearbox, float throttle, float brake, std::uint32_t handbrake,
                        float idle_speed, float max_speed, float engine_speed, float wheel_speed, float dt) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    if (gearbox && gearbox == g_changed.load(std::memory_order_acquire)) {
        field(gearbox, kClutchTarget) = g_game_target.load(std::memory_order_relaxed);
        g_changed.store(0, std::memory_order_release);
    }
    g_original(gearbox, throttle, brake, handbrake, idle_speed, max_speed, engine_speed, wheel_speed, dt);
    if (controlled(gearbox)) {
        const auto now = GetTickCount64();
        // The game has just written these fields itself, so they are safe to touch.
        const trans::ClutchState game{field(gearbox, kClutchRaw), field(gearbox, kClutchSmooth),
                                      field(gearbox, kClutchTarget)};
        const float limit = g_limit.load(std::memory_order_relaxed);
        const bool direct = g_direct.load(std::memory_order_relaxed);
        const auto used = direct ? trans::direct_clutch(game, limit) : trans::limit_clutch(game, limit);
        if (direct || limit < 0.999f) {
            g_game_target.store(game.target, std::memory_order_relaxed);
            g_changed.store(gearbox, std::memory_order_release);
            field(gearbox, kClutchRaw) = used.raw;
            field(gearbox, kClutchSmooth) = used.smooth;
            field(gearbox, kClutchTarget) = used.target;
        }
        g_rpm.store(engine_speed * kRpmPerRadian, std::memory_order_relaxed);
        g_idle.store(idle_speed * kRpmPerRadian, std::memory_order_relaxed);
        g_max.store(max_speed * kRpmPerRadian, std::memory_order_relaxed);
        g_wheel.store(wheel_speed * kRpmPerRadian, std::memory_order_relaxed);
        g_game_clutch.store(game.smooth, std::memory_order_relaxed);
        g_clutch.store(used.smooth, std::memory_order_relaxed);
        g_type.store(*reinterpret_cast<const int*>(gearbox + kClutchType), std::memory_order_relaxed);
        g_top_gear.store(integer(gearbox, kGearCount) - 1, std::memory_order_relaxed);
        g_steps.fetch_add(1, std::memory_order_relaxed);
        g_seen.store(gearbox, std::memory_order_relaxed);
        g_seen_tick.store(now, std::memory_order_release);
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
}

// Hooks one more function; null and a logged reason if that fails.
void* add_hook(const char* name, std::uintptr_t address, void* detour, void** original) {
    if (!address) return nullptr;
    auto* const target = reinterpret_cast<void*>(address);
    auto status = MH_CreateHook(target, detour, original);
    if (status == MH_OK) {
        status = MH_EnableHook(target);
        if (status != MH_OK) MH_RemoveHook(target);
    }
    mtlog::writef("%s hook: %s.", name, status == MH_OK ? "installed" : MH_StatusToString(status));
    return status == MH_OK ? target : nullptr;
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

} // namespace

bool installed() noexcept { return g_target != nullptr; }
bool drive_input_installed() noexcept { return g_step_target != nullptr; }

bool install(const memory::Image& image) {
    if (g_target) return true;
    const auto address = memory::find_unique(image, kUpdateClutchPattern);
    if (!address) {
        mtlog::write("Clutch hook: the game's clutch code is not as expected (other game build?). Not installed.");
        return false;
    }
    auto* const target = reinterpret_cast<void*>(address);
    void* original{};
    if (MH_CreateHook(target, reinterpret_cast<void*>(&update_clutch_hook), &original) != MH_OK) {
        mtlog::write("Clutch hook: could not be created.");
        return false;
    }
    g_original = reinterpret_cast<UpdateClutch>(original);
    if (MH_EnableHook(target) != MH_OK) {
        MH_RemoveHook(target);
        mtlog::write("Clutch hook: could not be enabled.");
        return false;
    }
    g_target = target;

    // Optional: without these the game still shifts, or parks the car on hills, by itself.
    g_gear_target = add_hook("Automatic shift", find_gear_logic(image), reinterpret_cast<void*>(&update_gear_hook),
        reinterpret_cast<void**>(&g_gear_original));
    g_step_target = add_hook("Drive input", memory::find_unique(image, kStepVehiclePattern),
        reinterpret_cast<void*>(&step_vehicle_hook), reinterpret_cast<void**>(&g_step_original));
    g_brake_target = add_hook("Brake", memory::find_unique(image, kUpdateBrakesPattern),
        reinterpret_cast<void*>(&update_brakes_hook), reinterpret_cast<void**>(&g_brake_original));
    mtlog::writef("Clutch hook installed at RVA 0x%llX.", static_cast<unsigned long long>(address - image.base));
    return true;
}

bool uninstall() {
    set_control({});
    if (!g_target) return true;
    if ((g_gear_target && MH_DisableHook(g_gear_target) != MH_OK) ||
        (g_step_target && MH_DisableHook(g_step_target) != MH_OK) ||
        (g_brake_target && MH_DisableHook(g_brake_target) != MH_OK) || MH_DisableHook(g_target) != MH_OK) {
        mtlog::write("Clutch hook: could not be disabled; staying loaded.");
        return false;
    }
    // A physics thread may still be inside the hook: wait until it has been idle a while.
    int idle = 0;
    for (int i = 0; i < 500 && idle < 10; ++i) {
        idle = g_in_flight.load(std::memory_order_acquire) == 0 ? idle + 1 : 0;
        Sleep(10);
    }
    if (idle < 10) {
        mtlog::write("Clutch hook: still in use; staying loaded.");
        return false;
    }
    if (g_gear_target) MH_RemoveHook(g_gear_target);
    if (g_step_target) MH_RemoveHook(g_step_target);
    if (g_brake_target) MH_RemoveHook(g_brake_target);
    g_brake_target = nullptr;
    MH_RemoveHook(g_target);
    g_step_target = nullptr;
    g_gear_target = nullptr;
    g_target = nullptr;
    mtlog::write("Clutch hook removed.");
    return true;
}

void set_control(const Control& control) noexcept {
    g_limit.store(control.engagement, std::memory_order_relaxed);
    g_direct.store(control.direct_clutch, std::memory_order_relaxed);
    g_hold_reverse.store(control.hold_reverse, std::memory_order_relaxed);
    g_hold_gear.store(control.hold_gear, std::memory_order_relaxed);
    g_free_roll.store(control.free_roll, std::memory_order_relaxed);
    g_pedals_known.store(control.pedals_known, std::memory_order_relaxed);
    g_player_throttle.store(control.player_throttle, std::memory_order_relaxed);
    g_player_brake.store(control.player_brake, std::memory_order_relaxed);
    g_reverse.store(control.reverse, std::memory_order_relaxed);
    g_vehicle.store(control.component ? control.vehicle : 0, std::memory_order_release);
    g_brake.store(control.brake, std::memory_order_relaxed);
    g_limit_tick.store(GetTickCount64(), std::memory_order_release);
    g_gearbox.store(control.component ? control.component + kGearboxOffset : 0, std::memory_order_release);
}

Engine engine() noexcept {
    Engine e;
    const auto gearbox = g_gearbox.load(std::memory_order_acquire);
    e.live = g_target && gearbox && g_seen.load(std::memory_order_relaxed) == gearbox &&
        GetTickCount64() - g_seen_tick.load(std::memory_order_acquire) < kStaleMs;
    e.steps = g_steps.load(std::memory_order_relaxed);
    if (!e.live) return e;
    e.rpm = g_rpm.load(std::memory_order_relaxed);
    e.idle_rpm = g_idle.load(std::memory_order_relaxed);
    e.max_rpm = g_max.load(std::memory_order_relaxed);
    e.wheel_rpm = g_wheel.load(std::memory_order_relaxed);
    e.clutch = g_clutch.load(std::memory_order_relaxed);
    e.game_clutch = g_game_clutch.load(std::memory_order_relaxed);
    e.top_gear = g_top_gear.load(std::memory_order_relaxed);
    for (int i = 0; i < kInputValues; ++i) e.inputs[i] = g_inputs[i].load(std::memory_order_relaxed);
    e.brake = g_brake_used.load(std::memory_order_relaxed);
    e.clutch_type = g_type.load(std::memory_order_relaxed);
    return e;
}

} // namespace physics_hook
