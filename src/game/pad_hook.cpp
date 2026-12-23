#include "game/pad_hook.hpp"

#include "core/fault_guard.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"

#include <Windows.h>
#include <Xinput.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <utility>

namespace pad_hook {
namespace {

// GetGameInput at the getter RVA starts `push rsi; sub rsp,30h; mov rax,[rip+...]`.
constexpr std::array<std::uint8_t, 12> kGetterCode{0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x05, 0x3C, 0xBD, 0x18, 0x04};
constexpr std::uint32_t kGameInputKindGamepad = 0x40000;
constexpr std::size_t kGetCurrentReadingSlot = 4;
constexpr std::size_t kReleaseSlot = 2;
constexpr std::size_t kGetGamepadStateSlot = 22;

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
std::atomic<std::uint32_t> g_hidden_buttons{};
std::atomic<bool> g_hide_left{}, g_hide_right{};
std::atomic<bool> g_handbrake{};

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

bool get_gamepad_state_hook(void* reading, GamepadState* state) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const auto original = g_original.load(std::memory_order_acquire);
    const bool result = original && original(reading, state);
    if (result && state) {
        g_raw_buttons.store(to_xinput(state->buttons), std::memory_order_relaxed);
        g_raw_left.store(clean(state->left_trigger), std::memory_order_relaxed);
        g_raw_right.store(clean(state->right_trigger), std::memory_order_relaxed);
        g_raw_tick.store(GetTickCount64(), std::memory_order_release);

        if (g_routing.load(std::memory_order_acquire)) {
            const float player_brake = g_hide_left.load() ? 0.0f : clean(state->left_trigger);
            const float player_throttle = g_hide_right.load() ? 0.0f : clean(state->right_trigger);
            trans::PedalContext context;
            context.gear = g_gear.load(std::memory_order_relaxed);
            context.engagement = g_engagement.load(std::memory_order_relaxed);
            context.stalled = g_stalled.load(std::memory_order_relaxed);
            context.speed = g_speed.load(std::memory_order_relaxed);
            const auto routed = trans::route_pedals({player_throttle, player_brake}, context);
            state->right_trigger = routed.game.throttle;
            state->left_trigger = routed.game.brake;
            state->buttons &= ~g_hidden_buttons.load(std::memory_order_relaxed);
            g_handbrake.store(routed.handbrake, std::memory_order_relaxed);
        }
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
    return result;
}

bool write_slot(void** slot, void* value) {
    DWORD old{};
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    InterlockedExchangePointer(slot, value);
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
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
    if (!g_stub) {
        g_stub = static_cast<Stub*>(VirtualAlloc(nullptr, sizeof(Stub), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!g_stub) { g_gave_up = true; return false; }
        constexpr std::uint8_t jump[8]{0xFF, 0x25, 0x02, 0x00, 0x00, 0x00, 0xCC, 0xCC};
        std::memcpy(g_stub->code, jump, sizeof(jump));
    }
    g_stub->target = reinterpret_cast<void*>(&get_gamepad_state_hook);
    FlushInstructionCache(GetCurrentProcess(), g_stub, sizeof(Stub));
    // Another mod (GTA6Master) may already have hooked this slot: we then call its stub as
    // our "original", and both filters apply.
    if (!write_slot(slot, g_stub)) {
        g_gave_up = true;
        mtlog::write("Pad hook: could not patch the gamepad reading table.");
        return false;
    }
    g_slot = slot;
    mtlog::write("Pad hook installed: pedals are routed through the manual gearbox.");
    return true;
}

bool uninstall() {
    g_routing.store(false, std::memory_order_release);
    if (!g_slot) return true;
    auto* const original = reinterpret_cast<void*>(g_original.load(std::memory_order_acquire));
    InterlockedExchangePointer(const_cast<void**>(&g_stub->target), original);
    if (*g_slot == g_stub) write_slot(g_slot, original);
    g_slot = nullptr;
    for (int i = 0; i < 100 && g_in_flight.load(std::memory_order_acquire) != 0; ++i) Sleep(10);
    Sleep(50); // a game thread may have read the slot just before it was restored
    mtlog::write("Pad hook removed.");
    return g_in_flight.load(std::memory_order_acquire) == 0;
}

RawPad latest() noexcept {
    RawPad pad;
    pad.present = g_slot && GetTickCount64() - g_raw_tick.load(std::memory_order_acquire) < 1000;
    if (!pad.present) return pad;
    pad.buttons = g_raw_buttons.load(std::memory_order_relaxed);
    pad.left_trigger = g_raw_left.load(std::memory_order_relaxed);
    pad.right_trigger = g_raw_right.load(std::memory_order_relaxed);
    return pad;
}

void set_routing(bool active, const trans::PedalContext& context, std::uint16_t hidden_xinput_buttons,
                 bool hide_left_trigger, bool hide_right_trigger) noexcept {
    g_gear.store(context.gear, std::memory_order_relaxed);
    g_engagement.store(context.engagement, std::memory_order_relaxed);
    g_stalled.store(context.stalled, std::memory_order_relaxed);
    g_speed.store(context.speed, std::memory_order_relaxed);
    g_hidden_buttons.store(to_gameinput(hidden_xinput_buttons), std::memory_order_relaxed);
    g_hide_left.store(hide_left_trigger, std::memory_order_relaxed);
    g_hide_right.store(hide_right_trigger, std::memory_order_relaxed);
    g_routing.store(active, std::memory_order_release);
    if (!active) g_handbrake.store(false, std::memory_order_relaxed);
}

bool wants_handbrake() noexcept { return g_handbrake.load(std::memory_order_relaxed); }

} // namespace pad_hook
