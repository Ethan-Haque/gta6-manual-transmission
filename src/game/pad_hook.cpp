#include "game/pad_hook.hpp"

#include "core/fault_guard.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/game_state.hpp"
#include "input/runner_keys.hpp"
#include "input/wheel.hpp"

#include <Windows.h>
#include <Xinput.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace pad_hook {
namespace {

// GetGameInput at the getter RVA starts `push rsi; sub rsp,30h; mov rax,[rip+...]`.
constexpr std::array<std::uint8_t, 12> kGetterCode{0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x05, 0x3C, 0xBD, 0x18, 0x04};
constexpr std::uint32_t kGameInputKindGamepad = 0x40000;
constexpr std::size_t kGetCurrentReadingSlot = 4;
constexpr std::size_t kReleaseSlot = 2;
constexpr std::size_t kGetDeviceSlot = 6;
constexpr std::size_t kGetGamepadStateSlot = 22;
constexpr std::size_t kSetRumbleStateSlot = 10; // of IGameInputDevice

struct GamepadState {
    std::uint32_t buttons;
    float left_trigger;
    float right_trigger;
    float left_x, left_y, right_x, right_y;
};
static_assert(sizeof(GamepadState) == 28);

using GetGamepadStateFn = bool (*)(void*, GamepadState*);
using GetCurrentReadingFn = long (*)(void*, std::uint32_t, void*, void**);
using ReleaseFn = unsigned long (*)(void*);
struct RumbleParams { float low, high, left_trigger, right_trigger; };
using GetDeviceFn = void (*)(void*, void**);
using SetRumbleStateFn = void (*)(void*, const RumbleParams*);

// A method of a COM object, null when it does not look like one.
template<typename F>
F method(void* object, std::size_t slot) {
    std::uintptr_t table{};
    F function{};
    if (!object || !memory::read(reinterpret_cast<std::uintptr_t>(object), table) ||
        !memory::read(table + slot * sizeof(void*), function) ||
        !memory::executable(reinterpret_cast<std::uintptr_t>(function))) return nullptr;
    return function;
}

// GameInputGamepadButtons <-> XInput buttons.
constexpr std::pair<std::uint32_t, int> kButtonMap[]{ // XINPUT_GAMEPAD_* are ints
    {0x0001, XINPUT_GAMEPAD_START}, {0x0002, XINPUT_GAMEPAD_BACK},
    {0x0004, XINPUT_GAMEPAD_A}, {0x0008, XINPUT_GAMEPAD_B},
    {0x0010, XINPUT_GAMEPAD_X}, {0x0020, XINPUT_GAMEPAD_Y},
    {0x0040, XINPUT_GAMEPAD_DPAD_UP}, {0x0080, XINPUT_GAMEPAD_DPAD_DOWN},
    {0x0100, XINPUT_GAMEPAD_DPAD_LEFT}, {0x0200, XINPUT_GAMEPAD_DPAD_RIGHT},
    {0x0400, XINPUT_GAMEPAD_LEFT_SHOULDER}, {0x0800, XINPUT_GAMEPAD_RIGHT_SHOULDER},
    {0x1000, XINPUT_GAMEPAD_LEFT_THUMB}, {0x2000, XINPUT_GAMEPAD_RIGHT_THUMB},
};

// The table slot points at this stub, never straight at the DLL, so unloading is safe even if
// another mod hooked the slot after us: the stub's target goes back to the game's function.
struct alignas(16) Stub {
    std::uint8_t code[8]; // jmp [rip+2]; int3; int3
    void* volatile target;
};
static_assert(offsetof(Stub, target) == 8);

void** g_slot{};
void* g_game_input{}; // the game's IGameInput
Stub* g_stub{};
std::atomic<GetGamepadStateFn> g_original{};
std::atomic<long> g_in_flight{};
ULONGLONG g_next_probe{};
bool g_gave_up{};

// Latest raw pad (written by the game's input thread, read by the tick).
std::atomic<std::uint16_t> g_raw_buttons{};
std::atomic<float> g_raw_left{}, g_raw_right{};
std::atomic<ULONGLONG> g_raw_tick{};

// Routing state (written by the tick).
std::atomic<bool> g_routing{};
std::atomic<int> g_gear{};
std::atomic<float> g_engagement{1.0f};
std::atomic<bool> g_stalled{};
std::atomic<float> g_speed{};
std::atomic<float> g_forward{};
std::atomic<bool> g_burnout{}, g_free_engine{}, g_free_roll{};
std::atomic<std::uint16_t> g_hidden_buttons{}, g_blocked_buttons{}; // XInput masks
std::atomic<std::uint32_t> g_own_keys{};
runner_keys::Linger g_keys;
std::atomic<std::uint32_t> g_captured_buttons{};
std::atomic<bool> g_hide_left{}, g_hide_right{};
std::atomic<bool> g_handbrake{};
std::atomic<float> g_held_brake{};
std::atomic<float> g_player_throttle{}, g_player_brake{};
std::atomic<bool> g_override{};
std::atomic<float> g_override_throttle{};
std::atomic<bool> g_key_throttle{};
std::atomic<float> g_eased{};
std::atomic<bool> g_easing{};
std::atomic<ULONGLONG> g_eased_tick{};
constexpr float kKeyThrottleRise = 0.35f, kKeyThrottleFall = 0.15f; // seconds for full travel

std::uint16_t to_xinput(std::uint32_t buttons) {
    std::uint16_t out{};
    for (const auto& [from, to] : kButtonMap) if (buttons & from) out |= static_cast<std::uint16_t>(to);
    return out;
}

std::uint32_t to_gameinput(std::uint16_t buttons) {
    std::uint32_t out{};
    for (const auto& [to, from] : kButtonMap) if (buttons & from) out |= to;
    return out;
}

float clean(float v) { return v == v ? v : 0.0f; }

// Key throttle, eased. A trigger passes through untouched.
float ease_throttle(float pressed) {
    const auto now = GetTickCount64();
    const float dt = static_cast<float>(std::min<ULONGLONG>(now - g_eased_tick.exchange(now), 100)) / 1000.0f;
    if (g_key_throttle.load(std::memory_order_relaxed)) g_easing.store(true, std::memory_order_relaxed);
    if (!g_easing.load(std::memory_order_relaxed)) {
        g_eased.store(0.0f, std::memory_order_relaxed);
        return pressed;
    }
    float value = g_eased.load(std::memory_order_relaxed);
    value = pressed > value ? std::min(pressed, value + dt / kKeyThrottleRise)
                            : std::max(pressed, value - dt / kKeyThrottleFall);
    g_eased.store(value, std::memory_order_relaxed);
    if (value == pressed && !g_key_throttle.load(std::memory_order_relaxed)) g_easing.store(false, std::memory_order_relaxed);
    return value;
}

bool write_slot(void** slot, void* value) {
    DWORD old{};
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    InterlockedExchangePointer(slot, value);
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

// The motors. Written by the tick (ours) and by whichever thread of the game sets its own.
void** g_rumble_slot{};
Stub* g_rumble_stub{};
bool g_rumble_failed{};
std::atomic<SetRumbleStateFn> g_rumble_original{};
std::atomic<float> g_low{}, g_high{};
std::atomic<float> g_game_low{}, g_game_high{}, g_game_left{}, g_game_right{};
std::atomic<bool> g_rumbling{};
std::atomic<ULONGLONG> g_rumble_tick{};
constexpr ULONGLONG kRumbleStaleMs = 500;

RumbleParams mixed_rumble() {
    return {std::max(g_low.load(std::memory_order_relaxed), g_game_low.load(std::memory_order_relaxed)),
        std::max(g_high.load(std::memory_order_relaxed), g_game_high.load(std::memory_order_relaxed)),
        g_game_left.load(std::memory_order_relaxed), g_game_right.load(std::memory_order_relaxed)};
}

void set_rumble_state_hook(void* device, const RumbleParams* params) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const RumbleParams game = params ? *params : RumbleParams{}; // null stops the motors
    g_game_low.store(clean(game.low), std::memory_order_relaxed);
    g_game_high.store(clean(game.high), std::memory_order_relaxed);
    g_game_left.store(clean(game.left_trigger), std::memory_order_relaxed);
    g_game_right.store(clean(game.right_trigger), std::memory_order_relaxed);
    if (const auto original = g_rumble_original.load(std::memory_order_acquire)) {
        const RumbleParams used = mixed_rumble();
        original(device, &used);
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
}

// Makes a slot of a method table point at `hook`, through a stub that outlives this DLL.
bool patch_slot(void** slot, Stub*& stub, void* hook) {
    if (!stub) {
        stub = static_cast<Stub*>(VirtualAlloc(nullptr, sizeof(Stub), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!stub) return false;
        constexpr std::uint8_t jump[8]{0xFF, 0x25, 0x02, 0x00, 0x00, 0x00, 0xCC, 0xCC};
        std::memcpy(stub->code, jump, sizeof(jump));
    }
    stub->target = hook;
    FlushInstructionCache(GetCurrentProcess(), stub, sizeof(Stub));
    return write_slot(slot, stub);
}

// Without this the game's rumble and ours would overwrite each other. Only once, on the tick.
void hook_rumble(void* device, SetRumbleStateFn set) {
    if (g_rumble_slot || g_rumble_failed) return;
    std::uintptr_t table{};
    if (!memory::read(reinterpret_cast<std::uintptr_t>(device), table)) return;
    auto** const slot = reinterpret_cast<void**>(table + kSetRumbleStateSlot * sizeof(void*));
    g_rumble_original.store(set, std::memory_order_release);
    if (patch_slot(slot, g_rumble_stub, reinterpret_cast<void*>(&set_rumble_state_hook))) {
        g_rumble_slot = slot;
        mtlog::write("Rumble hook installed.");
    } else {
        g_rumble_failed = true;
        mtlog::write("Rumble hook: could not be installed; the game's own rumble may cut in.");
    }
}

// Sends what the motors should do now.
bool send_rumble() noexcept {
    const auto get_reading = method<GetCurrentReadingFn>(g_slot ? g_game_input : nullptr, kGetCurrentReadingSlot);
    if (!get_reading) return false;
    bool sent = false;
    const bool ran = fault_guard::guarded([&] {
        void* reading{};
        if (get_reading(g_game_input, kGameInputKindGamepad, nullptr, &reading) < 0 || !reading) return;
        void* device{};
        if (const auto get_device = method<GetDeviceFn>(reading, kGetDeviceSlot)) get_device(reading, &device);
        if (const auto release = method<ReleaseFn>(reading, kReleaseSlot)) release(reading);
        if (!device) return;
        if (const auto set = method<SetRumbleStateFn>(device, kSetRumbleStateSlot)) {
            hook_rumble(device, set);
            // Never through the table once it is hooked: our own hook would take this for the game's rumble.
            const auto use = g_rumble_slot ? g_rumble_original.load(std::memory_order_acquire) : set;
            const RumbleParams params = mixed_rumble();
            use(device, &params);
            sent = true;
        }
        if (const auto release = method<ReleaseFn>(device, kReleaseSlot)) release(device);
    });
    return ran && sent;
}

// For log_buttons: everything seen since it last looked, so that nothing between two frames is missed.
std::atomic<bool> g_seen{};
std::atomic<std::uint32_t> g_seen_raw{}, g_passed_routed{}, g_passed_paused{}, g_passed_unrouted{};

// The other ways to read a pad, only counted: a stub adds one and goes on to the game's function.
struct alignas(16) CountStub {
    std::uint8_t code[16]; // lock inc dword [rip+17]; jmp [rip+3]; int3 x3
    void* target;
    volatile long calls;
};
static_assert(offsetof(CountStub, target) == 16 && offsetof(CountStub, calls) == 24);
struct Counted { std::size_t slot; const char* name; void** entry; CountStub* stub; bool reported; };
Counted g_counted[]{{7, "GetRawReport"}, {9, "GetControllerAxisState"}, {11, "GetControllerButtonState"},
    {13, "GetControllerSwitchState"}, {20, "GetArcadeStickState"}, {21, "GetFlightStickState"}, {23, "GetRacingWheelState"}};
bool g_counting{};

void count_other_reads() {
    if (g_counting || !g_slot) return;
    g_counting = true;
    void** const table = g_slot - kGetGamepadStateSlot;
    for (auto& c : g_counted) {
        void* function{};
        if (!memory::read(reinterpret_cast<std::uintptr_t>(table + c.slot), function) ||
            !memory::executable(reinterpret_cast<std::uintptr_t>(function))) continue;
        auto* const stub = static_cast<CountStub*>(VirtualAlloc(nullptr, sizeof(CountStub), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!stub) continue;
        constexpr std::uint8_t code[16]{0xF0, 0xFF, 0x05, 0x11, 0, 0, 0, 0xFF, 0x25, 0x03, 0, 0, 0, 0xCC, 0xCC, 0xCC};
        std::memcpy(stub->code, code, sizeof(code));
        stub->target = function;
        FlushInstructionCache(GetCurrentProcess(), stub, sizeof(CountStub));
        if (write_slot(table + c.slot, stub)) { c.entry = table + c.slot; c.stub = stub; }
    }
}

void stop_counting() {
    for (auto& c : g_counted) {
        if (c.entry && *c.entry == c.stub) write_slot(c.entry, c.stub->target);
        c.entry = nullptr; // the stub stays: it needs nothing of this DLL
    }
}

// A controller read through another method table would get past the hook.
void check_reading_table() {
    static ULONGLONG next = 0;
    static std::uintptr_t reported = 0;
    const auto now = GetTickCount64();
    if (now < next || !g_slot) return;
    next = now + 1000;
    const auto get_reading = method<GetCurrentReadingFn>(g_game_input, kGetCurrentReadingSlot);
    if (!get_reading) return;
    fault_guard::guarded([&] {
        void* reading{};
        if (get_reading(g_game_input, kGameInputKindGamepad, nullptr, &reading) < 0 || !reading) return;
        std::uintptr_t table{};
        memory::read(reinterpret_cast<std::uintptr_t>(reading), table);
        if (const auto release = method<ReleaseFn>(reading, kReleaseSlot)) release(reading);
        if (!table || table == reinterpret_cast<std::uintptr_t>(g_slot - kGetGamepadStateSlot) || table == reported) return;
        reported = table;
        mtlog::write("Pad: readings come through another method table, which is not hooked.");
    });
}

std::string names(std::uint32_t gameinput_buttons) {
    const auto mask = to_xinput(gameinput_buttons);
    std::vector<keys::Binding> list;
    for (const auto& b : keys::all()) if (b.kind == keys::Kind::PadButton && (mask & b.code)) list.push_back(b);
    return list.empty() ? "-" : keys::format_list(list);
}

bool key_held(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

bool get_gamepad_state_hook(void* reading, GamepadState* state) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const auto original = g_original.load(std::memory_order_acquire);
    const bool result = original && original(reading, state);
    if (result && state) {
        g_raw_buttons.store(to_xinput(state->buttons), std::memory_order_relaxed);
        g_raw_left.store(clean(state->left_trigger), std::memory_order_relaxed);
        g_raw_right.store(clean(state->right_trigger), std::memory_order_relaxed);
        g_raw_tick.store(GetTickCount64(), std::memory_order_release);

        // The tick stands still, as while loading: the motors must not go on.
        if (g_rumbling.load(std::memory_order_relaxed) &&
            GetTickCount64() - g_rumble_tick.load(std::memory_order_relaxed) > kRumbleStaleMs) set_rumble(0.0f, 0.0f);

        // In the pause menu every button and pedal is the game's.
        const bool paused = game_state::paused();
        g_seen_raw.fetch_or(state->buttons, std::memory_order_relaxed);
        auto* passed = paused ? &g_passed_paused : &g_passed_unrouted;
        if (!paused) state->buttons &= ~g_captured_buttons.load(std::memory_order_relaxed);
        if (paused) {
        } else if (g_override.load(std::memory_order_acquire)) {
            state->right_trigger = g_override_throttle.load(std::memory_order_relaxed);
            state->left_trigger = 0.0f;
        } else if (g_routing.load(std::memory_order_acquire)) {
            const float player_brake = g_hide_left.load() ? 0.0f : clean(state->left_trigger);
            const float player_throttle = ease_throttle(g_hide_right.load() ? 0.0f : clean(state->right_trigger));
            g_player_brake.store(player_brake, std::memory_order_relaxed);
            g_player_throttle.store(player_throttle, std::memory_order_relaxed);
            trans::PedalContext context;
            context.gear = g_gear.load(std::memory_order_relaxed);
            context.engagement = g_engagement.load(std::memory_order_relaxed);
            context.stalled = g_stalled.load(std::memory_order_relaxed);
            context.speed = g_speed.load(std::memory_order_relaxed);
            context.forward = g_forward.load(std::memory_order_relaxed);
            context.allow_burnout = g_burnout.load(std::memory_order_relaxed);
            context.free_engine = g_free_engine.load(std::memory_order_relaxed);
            context.free_roll = g_free_roll.load(std::memory_order_relaxed);
            const auto routed = trans::route_pedals({player_throttle, player_brake}, context);
            state->right_trigger = routed.game.throttle;
            state->left_trigger = routed.game.brake;
            // The keys are read here, not in the tick: a press must not slip through between two frames.
            const auto hidden = runner_keys::hidden(g_hidden_buttons.load(std::memory_order_relaxed),
                g_own_keys.load(std::memory_order_relaxed), g_keys.update(runner_keys::held_keys(key_held), GetTickCount64()));
            state->buttons &= ~to_gameinput(static_cast<std::uint16_t>(hidden | g_blocked_buttons.load(std::memory_order_relaxed) |
                wheel::claimed_echo_buttons()));
            passed = &g_passed_routed;
            g_handbrake.store(routed.handbrake, std::memory_order_relaxed);
            g_held_brake.store(routed.handbrake ? player_brake : 0.0f, std::memory_order_relaxed);
        }
        passed->fetch_or(state->buttons, std::memory_order_relaxed);
        g_seen.store(true, std::memory_order_release);
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
    return result;
}

} // namespace

bool installed() noexcept { return g_slot != nullptr; }

bool install(std::uintptr_t image_base, std::uint32_t getter_rva, std::uint32_t global_rva) {
    if (g_slot) return true;
    if (g_gave_up || !image_base) return false;
    const auto now = GetTickCount64();
    if (now < g_next_probe) return false;
    g_next_probe = now + 2000;

    std::array<std::uint8_t, kGetterCode.size()> code{};
    if (!memory::read(image_base + getter_rva, code.data(), code.size()) || code != kGetterCode) {
        g_gave_up = true;
        mtlog::write("Pad hook: GameInput code not as expected (other game build?). Pedal routing is off.");
        return false;
    }
    std::uintptr_t game_input{}, input_table{};
    if (!memory::read(image_base + global_rva, game_input) || !game_input) return false; // not created yet
    GetCurrentReadingFn get_current_reading{};
    if (!memory::read(game_input, input_table) ||
        !memory::read(input_table + kGetCurrentReadingSlot * sizeof(void*), get_current_reading) ||
        !memory::executable(reinterpret_cast<std::uintptr_t>(get_current_reading))) {
        g_gave_up = true;
        mtlog::write("Pad hook: the game's GameInput object is unreadable.");
        return false;
    }
    void* reading{};
    long hr{};
    if (!fault_guard::guarded([&] {
            hr = get_current_reading(reinterpret_cast<void*>(game_input), kGameInputKindGamepad, nullptr, &reading);
        })) {
        g_gave_up = true;
        mtlog::write("Pad hook: GetCurrentReading faulted.");
        return false;
    }
    if (hr < 0 || !reading) return false; // no pad reading yet; try again later

    std::uintptr_t reading_table{};
    GetGamepadStateFn original{};
    ReleaseFn release{};
    const bool readable = memory::read(reinterpret_cast<std::uintptr_t>(reading), reading_table) &&
        memory::read(reading_table + kGetGamepadStateSlot * sizeof(void*), original) &&
        memory::read(reading_table + kReleaseSlot * sizeof(void*), release) &&
        memory::executable(reinterpret_cast<std::uintptr_t>(original)) &&
        memory::executable(reinterpret_cast<std::uintptr_t>(release));
    if (release && memory::executable(reinterpret_cast<std::uintptr_t>(release)))
        fault_guard::guarded([&] { release(reading); });
    if (!readable) {
        g_gave_up = true;
        mtlog::write("Pad hook: the gamepad reading table is unreadable.");
        return false;
    }

    auto* slot = reinterpret_cast<void**>(reading_table + kGetGamepadStateSlot * sizeof(void*));
    g_original.store(original, std::memory_order_release);
    // Another mod (GTA6Master) may already have hooked this slot: we then call its stub as
    // our "original", and both filters apply.
    if (!patch_slot(slot, g_stub, reinterpret_cast<void*>(&get_gamepad_state_hook))) {
        g_gave_up = true;
        mtlog::write("Pad hook: could not patch the gamepad reading table.");
        return false;
    }
    g_slot = slot;
    g_game_input = reinterpret_cast<void*>(game_input);
    mtlog::write("Pad hook installed: pedals are routed through the manual gearbox.");
    return true;
}

bool uninstall() {
    g_routing.store(false, std::memory_order_release);
    g_override.store(false, std::memory_order_release);
    g_captured_buttons.store(0, std::memory_order_relaxed);
    if (!g_slot) return true;
    stop_counting();
    set_rumble(0.0f, 0.0f);
    if (g_rumble_slot) {
        auto* const rumble = reinterpret_cast<void*>(g_rumble_original.load(std::memory_order_acquire));
        InterlockedExchangePointer(const_cast<void**>(&g_rumble_stub->target), rumble);
        if (*g_rumble_slot == g_rumble_stub) write_slot(g_rumble_slot, rumble);
        g_rumble_slot = nullptr;
    }
    auto* const original = reinterpret_cast<void*>(g_original.load(std::memory_order_acquire));
    InterlockedExchangePointer(const_cast<void**>(&g_stub->target), original);
    if (*g_slot == g_stub) write_slot(g_slot, original);
    g_slot = nullptr;
    for (int i = 0; i < 100 && g_in_flight.load(std::memory_order_acquire) != 0; ++i) Sleep(10);
    Sleep(50); // a game thread may have read the slot just before it was restored
    mtlog::write("Pad hook removed.");
    return g_in_flight.load(std::memory_order_acquire) == 0;
}

bool set_rumble(float low, float high) noexcept {
    low = std::clamp(clean(low), 0.0f, 1.0f);
    high = std::clamp(clean(high), 0.0f, 1.0f);
    const bool on = low > 0.0f || high > 0.0f;
    g_rumble_tick.store(GetTickCount64(), std::memory_order_relaxed);
    g_low.store(low, std::memory_order_relaxed);
    g_high.store(high, std::memory_order_relaxed);
    // Silent before and still: nothing to send. Otherwise once more, so that the motors stop.
    if (!g_rumbling.exchange(on, std::memory_order_acq_rel) && !on) return true;
    return send_rumble();
}

float player_throttle() noexcept { return g_player_throttle.load(std::memory_order_relaxed); }
float player_brake() noexcept { return g_player_brake.load(std::memory_order_relaxed); }

RawPad latest() noexcept {
    RawPad pad;
    pad.present = g_slot && GetTickCount64() - g_raw_tick.load(std::memory_order_acquire) < 1000;
    if (!pad.present) return pad;
    pad.buttons = g_raw_buttons.load(std::memory_order_relaxed);
    pad.left_trigger = g_raw_left.load(std::memory_order_relaxed);
    pad.right_trigger = g_raw_right.load(std::memory_order_relaxed);
    return pad;
}

void set_routing(bool active, const trans::PedalContext& context, const Hidden& hidden) noexcept {
    g_gear.store(context.gear, std::memory_order_relaxed);
    g_engagement.store(context.engagement, std::memory_order_relaxed);
    g_stalled.store(context.stalled, std::memory_order_relaxed);
    g_speed.store(context.speed, std::memory_order_relaxed);
    g_forward.store(context.forward, std::memory_order_relaxed);
    g_burnout.store(context.allow_burnout, std::memory_order_relaxed);
    g_free_roll.store(context.free_roll, std::memory_order_relaxed);
    g_free_engine.store(context.free_engine, std::memory_order_relaxed);
    g_hidden_buttons.store(hidden.buttons, std::memory_order_relaxed);
    g_blocked_buttons.store(hidden.blocked, std::memory_order_relaxed);
    g_own_keys.store(hidden.keys, std::memory_order_relaxed);
    g_hide_left.store(hidden.left_trigger, std::memory_order_relaxed);
    g_hide_right.store(hidden.right_trigger, std::memory_order_relaxed);
    g_routing.store(active, std::memory_order_release);
    if (!active) {
        g_handbrake.store(false, std::memory_order_relaxed);
        g_held_brake.store(0.0f, std::memory_order_relaxed);
    }
}

void log_buttons() noexcept {
    if (!g_slot) return;
    count_other_reads();
    check_reading_table();
    for (auto& c : g_counted) {
        if (!c.stub || c.reported || c.stub->calls == 0) continue;
        c.reported = true;
        mtlog::writef("Pad: the game also reads %s.", c.name);
    }
    struct Seen {
        std::uint32_t raw, routed, paused, unrouted, keys;
        bool operator==(const Seen&) const = default;
    };
    if (!g_seen.exchange(false, std::memory_order_acq_rel)) return; // no reading this frame
    static Seen last{};
    const Seen now{g_seen_raw.exchange(0), g_passed_routed.exchange(0), g_passed_paused.exchange(0),
        g_passed_unrouted.exchange(0), runner_keys::held_keys(key_held)};
    if (now == last) return;
    last = now;
    std::vector<keys::Binding> held;
    for (std::size_t i = 0; i < runner_keys::kKeys.size(); ++i)
        if (now.keys & (1u << i)) held.push_back({keys::Kind::Key, runner_keys::kKeys[i].code});
    mtlog::writef("Pad: pressed %s, game gets %s (paused %s, not driving %s), keys %s.", names(now.raw).c_str(),
        names(now.routed).c_str(), names(now.paused).c_str(), names(now.unrouted).c_str(),
        held.empty() ? "-" : keys::format_list(held).c_str());
}

void set_captured(std::uint16_t xinput_buttons) noexcept {
    g_captured_buttons.store(to_gameinput(xinput_buttons), std::memory_order_relaxed);
}

void set_override(bool active, float throttle) noexcept {
    g_override_throttle.store(throttle, std::memory_order_relaxed);
    g_override.store(active, std::memory_order_release);
}

void set_key_throttle(bool held) noexcept { g_key_throttle.store(held, std::memory_order_relaxed); }

float held_brake() noexcept { return g_held_brake.load(std::memory_order_relaxed); }

bool wants_handbrake() noexcept { return g_handbrake.load(std::memory_order_relaxed); }

} // namespace pad_hook
