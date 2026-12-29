#include "game/pad_hook.hpp"

#include "core/fault_guard.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/game_state.hpp"
#include "input/input.hpp"
#include "input/key_route.hpp"
#include "input/pad_router.hpp"
#include "input/runner_keys.hpp"
#include "input/wheel.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace pad_hook {
namespace {

// GetGameInput at the getter RVA starts `push rsi; sub rsp,30h; mov rax,[rip+...]`.
constexpr std::array<std::uint8_t, 12> kGetterCode{0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x05, 0x3C, 0xBD, 0x18, 0x04};
constexpr std::uint32_t kGameInputKindGamepad = 0x40000;
constexpr std::size_t kGetCurrentReadingSlot = 4;
constexpr std::size_t kReleaseSlot = 2;
constexpr std::size_t kGetDeviceSlot = 6;
constexpr std::size_t kGetKeyCountSlot = 14, kGetKeyStateSlot = 15;
constexpr std::size_t kGetGamepadStateSlot = 22;
constexpr std::size_t kSetRumbleStateSlot = 10; // of IGameInputDevice

struct GamepadState {
    std::uint32_t buttons;
    float left_trigger;
    float right_trigger;
    float left_x, left_y, right_x, right_y;
};
static_assert(sizeof(GamepadState) == 28);

struct KeyState {
    std::uint32_t scan_code, code_point;
    std::uint8_t virtual_key;
    bool dead_key;
};
static_assert(sizeof(KeyState) == 12);

using GetGameInputFn = void* (*)();
using GetKeyCountFn = std::uint32_t (*)(void*);
using GetKeyStateFn = std::uint32_t (*)(void*, std::uint32_t, KeyState*);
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
ULONGLONG g_missing_since{}; // the game has no IGameInput, 0 when it has
bool g_asked_for_input{};

// Latest raw pad (written by the game's input thread, read by the tick).
std::atomic<std::uint16_t> g_raw_buttons{};
std::atomic<float> g_raw_left{}, g_raw_right{};
std::atomic<ULONGLONG> g_raw_tick{};

input::PadRouter g_router; // set up by the tick, used by the game's input thread

float clean(float v) { return v == v ? v : 0.0f; }

dev::VirtualPad g_virtual;

bool write_slot(void** slot, void* value) {
    DWORD old{};
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    InterlockedExchangePointer(slot, value);
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

// --- the keyboard, where the game reads it itself: Darner hands the keys to it through this library ---
input::KeyRoute g_route; // only touched by the thread that reads the pad
std::atomic<bool> g_keys_direct{}, g_keyboard{}, g_menu_keys{};
std::array<std::atomic<std::uint64_t>, 4> g_driving_keys{}; // bits of virtual-key codes
constexpr std::size_t kMostKeys = 256;

void** g_count_slot{};
void** g_state_slot{};
Stub* g_count_stub{};
Stub* g_state_stub{};
bool g_keys_failed{};
std::atomic<GetKeyCountFn> g_count_original{};
std::atomic<GetKeyStateFn> g_state_original{};
std::mutex g_keys_mutex; // guards the filter
input::KeyFilter g_key_filter;

void claim_driving_keys(const input::KeySet& keys) noexcept {
    std::array<std::uint64_t, 4> words{};
    for (std::size_t i = 0; i < keys.size(); ++i) if (keys[i]) words[i / 64] |= std::uint64_t{1} << (i % 64);
    for (std::size_t i = 0; i < words.size(); ++i) g_driving_keys[i].store(words[i], std::memory_order_relaxed);
}

input::KeySet claimed_keys() noexcept {
    input::KeySet claimed;
    if (!g_keys_direct.load(std::memory_order_relaxed) || game_state::paused()) return claimed;
    for (std::size_t i = 0; i < claimed.size(); ++i)
        if (g_driving_keys[i / 64].load(std::memory_order_relaxed) & (std::uint64_t{1} << (i % 64))) claimed.set(i);
    if (g_menu_keys.load(std::memory_order_relaxed)) for (const auto key : input::kMenuKeys) claimed.set(key);
    return claimed;
}

// The keys that are down, without those that are the mod's.
std::uint32_t games_keys(void* reading, std::array<KeyState, kMostKeys>& keys) {
    const auto original = g_state_original.load(std::memory_order_acquire);
    const auto count = original ? std::min<std::uint32_t>(original(reading, kMostKeys, keys.data()), kMostKeys) : 0u;
    input::KeySet down;
    for (std::uint32_t i = 0; i < count; ++i) down.set(keys[i].virtual_key);
    input::KeySet hidden;
    {
        std::lock_guard lock(g_keys_mutex);
        hidden = g_key_filter.update(down, claimed_keys());
    }
    const auto end = std::remove_if(keys.begin(), keys.begin() + count, [&](const KeyState& k) { return hidden[k.virtual_key]; });
    return static_cast<std::uint32_t>(end - keys.begin());
}

std::uint32_t get_key_count_hook(void* reading) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    std::array<KeyState, kMostKeys> keys;
    const auto count = games_keys(reading, keys);
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
    return count;
}

std::uint32_t get_key_state_hook(void* reading, std::uint32_t room, KeyState* out) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    std::array<KeyState, kMostKeys> keys;
    const auto count = out ? std::min(games_keys(reading, keys), room) : 0u;
    std::copy_n(keys.begin(), count, out);
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
    return count;
}

// --- Tequila's native mode (answer_through_import) ---
// It takes our pad in the place of its own, and leaves out what its keyboard and mouse press on the pad. So it only
// gets a reading when the mod changed something in it; without one it goes on with its own.
constexpr long kReadingNotFound = static_cast<long>(0x838A0003);
constexpr std::size_t kThunkCall = 0x23; // in the game's getter: call to `jmp [GameInputCreate]`
bool g_by_import{};
void** g_import_slot{};
void** g_current_slot{};
Stub* g_import_stub{};
Stub* g_current_stub{};
void* g_import_original{};
std::atomic<GetCurrentReadingFn> g_current_original{};
thread_local void* t_answered{}; // the reading that is already changed, and what it became
thread_local GamepadState t_answer{};

// For our own use: past our hook, which may hold a reading back.
GetCurrentReadingFn current_reading() {
    const auto original = g_current_original.load(std::memory_order_acquire);
    return g_current_slot && original ? original : method<GetCurrentReadingFn>(g_slot ? g_game_input : nullptr, kGetCurrentReadingSlot);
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
constexpr ULONGLONG kInputGraceMs = 5000;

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

// Both functions or none: a count that does not fit the keys would be worse than a key too many. Only once, on the tick.
void hook_keys() {
    if (g_count_slot || g_keys_failed || !g_slot) return;
    void** const table = g_slot - kGetGamepadStateSlot;
    GetKeyCountFn count{};
    GetKeyStateFn state{};
    g_keys_failed = true;
    if (memory::read(reinterpret_cast<std::uintptr_t>(table + kGetKeyCountSlot), count) &&
        memory::read(reinterpret_cast<std::uintptr_t>(table + kGetKeyStateSlot), state) &&
        memory::executable(reinterpret_cast<std::uintptr_t>(count)) && memory::executable(reinterpret_cast<std::uintptr_t>(state))) {
        g_count_original.store(count, std::memory_order_release);
        g_state_original.store(state, std::memory_order_release);
        if (patch_slot(table + kGetKeyStateSlot, g_state_stub, reinterpret_cast<void*>(&get_key_state_hook))) {
            g_state_slot = table + kGetKeyStateSlot;
            if (patch_slot(table + kGetKeyCountSlot, g_count_stub, reinterpret_cast<void*>(&get_key_count_hook))) {
                g_count_slot = table + kGetKeyCountSlot;
                g_keys_failed = false;
            } else {
                write_slot(g_state_slot, reinterpret_cast<void*>(state));
                g_state_slot = nullptr;
            }
        }
    }
    mtlog::write(g_keys_failed ? "Key hook: could not be installed; the mod's keys also work in the game." : "Key hook installed.");
}

// Takes a hook out of its slot. The stub stays and leads to the original from now on.
void restore_slot(void**& slot, Stub* stub, void* original) {
    if (!slot) return;
    InterlockedExchangePointer(const_cast<void**>(&stub->target), original);
    if (*slot == stub) write_slot(slot, original);
    slot = nullptr;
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

// Sends what the motors should do now. Or only hooks the game's own rumble, which needs the device too.
bool send_rumble(bool only_hook = false) noexcept {
    const auto get_reading = current_reading();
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
            if (!only_hook) {
                // Never through the table once it is hooked: our own hook would take this for the game's rumble.
                const auto use = g_rumble_slot ? g_rumble_original.load(std::memory_order_acquire) : set;
                const RumbleParams params = mixed_rumble();
                use(device, &params);
                sent = true;
            }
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
    const auto get_reading = current_reading();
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
    const auto mask = input::to_xinput(gameinput_buttons);
    std::vector<keys::Binding> list;
    for (const auto& b : keys::all()) if (b.kind == keys::Kind::PadButton && (mask & b.code)) list.push_back(b);
    return list.empty() ? "-" : keys::format_list(list);
}

std::uint32_t held_keys() { return runner_keys::held_keys(input::key_down); }

// `state` is what the runner gives, before any change of ours.
void watch_key_route(const GamepadState& state) {
    if (!g_router.routing() || g_virtual.active() || game_state::paused()) return;
    constexpr float kRest = 0.3f; // sticks do not rest at 0 exactly
    const auto rests = [](float v) { return std::fabs(clean(v)) < kRest; };
    const bool at_rest = !state.buttons && clean(state.left_trigger) < 0.05f && clean(state.right_trigger) < 0.05f &&
        rests(state.left_x) && rests(state.left_y) && rests(state.right_x) && rests(state.right_y);
    const bool held = input::key_down(input::kThrottleKey) && input::game_has_focus();
    const bool direct = g_route.update({held, clean(state.right_trigger), at_rest}, GetTickCount64());
    if (g_keys_direct.exchange(direct, std::memory_order_relaxed) != direct)
        mtlog::write(direct ? "The game reads the keyboard itself: W and S are routed as keys." : "The keyboard comes through the pad.");
}

bool get_gamepad_state_hook(void* reading, GamepadState* state) {
    if (state && reading && reading == t_answered) { // once a frame is enough
        *state = t_answer;
        t_answered = nullptr;
        return true;
    }
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const auto original = g_original.load(std::memory_order_acquire);
    const bool result = original && original(reading, state);
    if (result && state) {
        watch_key_route(*state);
        if (g_virtual.active()) {
            dev::PadValues used{state->buttons, clean(state->left_trigger), clean(state->right_trigger), clean(state->left_x)};
            if (g_virtual.apply(used, GetTickCount64())) {
                state->buttons = used.buttons;
                state->left_trigger = used.left;
                state->right_trigger = used.right;
                state->left_x = used.stick;
                state->left_y = 0.0f;
                if (used.look != 0.0f) state->right_y = used.look;
            }
        }
        const auto pressed = input::to_xinput(state->buttons);
        g_raw_left.store(clean(state->left_trigger), std::memory_order_relaxed);
        g_raw_right.store(clean(state->right_trigger), std::memory_order_relaxed);

        // The tick stands still, as while loading: the motors must not go on.
        if (g_rumbling.load(std::memory_order_relaxed) &&
            GetTickCount64() - g_rumble_tick.load(std::memory_order_relaxed) > kRumbleStaleMs) set_rumble(0.0f, 0.0f);

        // In the pause menu every button and pedal is the game's.
        const bool paused = game_state::paused();
        g_seen_raw.fetch_or(state->buttons, std::memory_order_relaxed);
        input::Pad pad{state->buttons, state->left_trigger, state->right_trigger};
        const bool direct = g_keys_direct.load(std::memory_order_relaxed);
        const input::PadRouter::Moment moment{GetTickCount64(), paused, direct ? nullptr : &held_keys,
            direct ? nullptr : &wheel::claimed_echo_buttons};
        // While the player drives with keys that the game reads itself, the tick routes those; the resting pad must not overwrite them.
        const auto routed = key_pedals() ? g_router.apply_buttons(pad, moment) : g_router.apply(pad, moment);
        // After the router: the tick must not see a press before it is known whose it is.
        g_raw_buttons.store(pressed, std::memory_order_release);
        g_raw_tick.store(GetTickCount64(), std::memory_order_release);
        state->buttons = pad.buttons;
        state->left_trigger = pad.left;
        state->right_trigger = pad.right;
        using Result = input::PadRouter::Result;
        auto* const passed = routed == Result::Paused ? &g_passed_paused
            : routed == Result::Routed ? &g_passed_routed : &g_passed_unrouted;
        passed->fetch_or(state->buttons, std::memory_order_relaxed);
        g_seen.store(true, std::memory_order_release);
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
    return result;
}

// Whether the game has to get `now` in the place of `raw`, the runner's.
bool must_answer(const GamepadState& raw, const GamepadState& now) {
    const bool rests = !raw.buttons && clean(raw.left_trigger) < 0.05f && clean(raw.right_trigger) < 0.05f;
    if (rests && g_keyboard.load(std::memory_order_relaxed) && !g_virtual.active()) return false; // the runner's keys drive
    return std::memcmp(&raw, &now, sizeof(raw)) != 0;
}

long get_current_reading_hook(void* input, std::uint32_t kind, void* device, void** out) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    t_answered = nullptr;
    const auto original = g_current_original.load(std::memory_order_acquire);
    long result = original ? original(input, kind, device, out) : kReadingNotFound;
    if (result >= 0 && out && *out && kind == kGameInputKindGamepad) {
        const auto read = g_original.load(std::memory_order_acquire);
        GamepadState raw{}, now{};
        // Also when it is held back: the mod itself always sees the pad.
        if (read && read(*out, &raw) && get_gamepad_state_hook(*out, &now)) {
            if (must_answer(raw, now)) {
                t_answered = *out;
                t_answer = now;
            } else {
                if (const auto release = method<ReleaseFn>(*out, kReleaseSlot)) release(*out);
                *out = nullptr;
                result = kReadingNotFound;
            }
        }
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
    return result;
}

// Where the game keeps the address of GameInputCreate, or null. By its code, as Tequila changes the list of imports.
void** find_import(std::uintptr_t getter) {
    std::uint8_t call{}, jump[2]{};
    std::int32_t distance{};
    const auto at = getter + kThunkCall;
    if (!memory::read(at, call) || call != 0xE8 || !memory::read(at + 1, distance)) return nullptr;
    const auto thunk = at + 5 + static_cast<std::intptr_t>(distance);
    if (!memory::read(thunk, jump) || jump[0] != 0xFF || jump[1] != 0x25 || !memory::read(thunk + 2, distance)) return nullptr;
    const auto slot = thunk + 6 + static_cast<std::intptr_t>(distance);
    std::uintptr_t create{};
    if (slot % sizeof(void*) || !memory::read(slot, create) || !memory::executable(create)) return nullptr;
    return reinterpret_cast<void**>(slot);
}

// Another address in the import is all Tequila looks for, so the stub leads straight on to its function.
void hook_import(std::uintptr_t getter, std::uintptr_t input_table, GetCurrentReadingFn original) {
    void** const import = find_import(getter);
    if (!import) return;
    auto** const current = reinterpret_cast<void**>(input_table + kGetCurrentReadingSlot * sizeof(void*));
    g_current_original.store(original, std::memory_order_release);
    if (!patch_slot(current, g_current_stub, reinterpret_cast<void*>(&get_current_reading_hook))) return;
    g_current_slot = current;
    g_import_original = *import;
    if (!patch_slot(import, g_import_stub, g_import_original)) {
        restore_slot(g_current_slot, g_current_stub, reinterpret_cast<void*>(original));
        return;
    }
    g_import_slot = import;
}

} // namespace

void answer_through_import() noexcept { g_by_import = true; }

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
    if (!memory::read(image_base + global_rva, game_input)) return false;
    if (!game_input) {
        // Not created yet, or never: Darner reads the pads in the game's place, but passes them through this library once
        // somebody asks for it. The game's own getter does that. On the game's thread, so not twice at once.
        if (!g_missing_since) g_missing_since = now;
        if (g_asked_for_input || now - g_missing_since < kInputGraceMs) return false;
        g_asked_for_input = true;
        void* created{};
        const bool ran = fault_guard::guarded([&] { created = reinterpret_cast<GetGameInputFn>(image_base + getter_rva)(); });
        mtlog::write(ran && created ? "Pad hook: the game had no GameInput; asked for one." : "Pad hook: the game has no GameInput. Pedal routing is off.");
        if (!ran || !created || !memory::read(image_base + global_rva, game_input) || !game_input) return false;
    }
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
    if (g_by_import) hook_import(image_base + getter_rva, input_table, get_current_reading);
    mtlog::write("Pad hook installed: pedals are routed through the manual gearbox.");
    return true;
}

bool uninstall() {
    release_virtual();
    set_routing(false, {}, {});
    set_override(false, 0.0f);
    set_captured(0);
    set_layer({});
    if (!g_slot) return true;
    stop_counting();
    set_rumble(0.0f, 0.0f);
    restore_slot(g_import_slot, g_import_stub, g_import_original); // first: from here on Tequila reads its own pad
    restore_slot(g_current_slot, g_current_stub, reinterpret_cast<void*>(g_current_original.load(std::memory_order_acquire)));
    restore_slot(g_rumble_slot, g_rumble_stub, reinterpret_cast<void*>(g_rumble_original.load(std::memory_order_acquire)));
    restore_slot(g_count_slot, g_count_stub, reinterpret_cast<void*>(g_count_original.load(std::memory_order_acquire)));
    restore_slot(g_state_slot, g_state_stub, reinterpret_cast<void*>(g_state_original.load(std::memory_order_acquire)));
    restore_slot(g_slot, g_stub, reinterpret_cast<void*>(g_original.load(std::memory_order_acquire)));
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

Motors game_rumble() noexcept { return {g_game_low.load(std::memory_order_relaxed), g_game_high.load(std::memory_order_relaxed)}; }

void watch_game_rumble() noexcept {
    if (!g_rumble_slot && !g_rumble_failed) send_rumble(true);
}

float player_throttle() noexcept { return g_router.player_throttle(); }
float player_brake() noexcept { return g_router.player_brake(); }

RawPad latest() noexcept {
    RawPad pad;
    pad.present = g_slot && GetTickCount64() - g_raw_tick.load(std::memory_order_acquire) < 1000;
    if (!pad.present) return pad;
    pad.buttons = g_raw_buttons.load(std::memory_order_acquire);
    pad.layered = g_router.layered();
    pad.passed = g_router.passed();
    pad.left_trigger = g_raw_left.load(std::memory_order_relaxed);
    pad.right_trigger = g_raw_right.load(std::memory_order_relaxed);
    return pad;
}

void set_routing(bool active, const trans::PedalContext& context, const Hidden& hidden) noexcept {
    g_router.set_routing(active, context, hidden);
    claim_driving_keys(active ? hidden.own_keys : input::KeySet{});
    if (!active || !key_pedals()) return;
    const auto keys = input::held_pedals();
    g_router.route({keys.throttle, keys.brake}, GetTickCount64());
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
        g_passed_unrouted.exchange(0), held_keys()};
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
    g_router.set_captured(xinput_buttons);
    g_menu_keys.store(xinput_buttons != 0, std::memory_order_relaxed);
}

void set_layer(const input::ViewLayer::Setup& setup) noexcept { g_router.set_layer(setup); }

void set_override(bool active, float throttle) noexcept { g_router.set_override(active, throttle); }

bool virtual_supported() noexcept { return latest().present; }
void set_virtual(const dev::PadValues& pad) noexcept { g_virtual.set(pad, GetTickCount64()); }
void release_virtual() noexcept { g_virtual.release(); }
bool virtual_touched() noexcept { return g_virtual.active() && g_virtual.touched(); }

void set_key_throttle(bool held) noexcept { g_router.set_key_throttle(held); }

bool keys_become_buttons() noexcept { return !g_keys_direct.load(std::memory_order_relaxed); }

void set_keyboard(bool active) noexcept {
    g_keyboard.store(active, std::memory_order_relaxed);
    if (!keys_become_buttons()) hook_keys();
}

// Where the runner makes a pad of the keyboard, its pedals are routed like any other. So are the test driver's.
bool key_pedals() noexcept {
    return g_keyboard.load(std::memory_order_relaxed) && !keys_become_buttons() && !g_virtual.active();
}

float held_brake() noexcept { return g_router.held_brake(); }

bool wants_handbrake() noexcept { return g_router.wants_handbrake(); }

} // namespace pad_hook
