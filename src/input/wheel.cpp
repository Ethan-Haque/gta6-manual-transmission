#include "input/wheel.hpp"

#include "core/log.hpp"
#include "game/game_state.hpp"

#include <Windows.h>

#include <MinHook.h>

#include <atomic>
#include <mutex>

namespace wheel {
namespace {

using GetRawInputDataFn = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);

void* g_target{};
GetRawInputDataFn g_original{};
std::atomic<long> g_in_flight{};
std::atomic<std::uint16_t> g_claimed{}, g_flicked{};
std::atomic<bool> g_logged{};
std::atomic<std::uint64_t> g_moved{}, g_moved_claimed{}; // when, for echo()
std::mutex g_mutex; // guards what follows
Flicks g_flicks;
HRAWINPUT g_last_input{};
LONG g_last_time{};

// True if this movement is the mod's.
bool claim_movement(HRAWINPUT input, int delta) {
    const auto claimed = g_claimed.load(std::memory_order_relaxed);
    if (!delta || !(claimed & (delta > 0 ? kUp : kDown)) || game_state::paused()) return false;
    if (GetAsyncKeyState(VK_TAB) & 0x8000) return false; // in the weapon wheel it picks an item
    std::lock_guard lock(g_mutex);
    const LONG time = GetMessageTime();
    if (input == g_last_input && time == g_last_time) return true; // the same message, read twice
    g_last_input = input;
    g_last_time = time;
    if (const int flick = g_flicks.add(delta, GetTickCount64()))
        g_flicked.store(flick > 0 ? kUp : kDown, std::memory_order_relaxed);
    return true;
}

UINT WINAPI get_raw_input_data_hook(HRAWINPUT input, UINT command, LPVOID data, PUINT size, UINT header_size) {
    g_in_flight.fetch_add(1, std::memory_order_acq_rel);
    const UINT result = g_original(input, command, data, size, header_size);
    if (command == RID_INPUT && data && result != static_cast<UINT>(-1) && result >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE)) {
        auto& raw = *static_cast<RAWINPUT*>(data);
        if (raw.header.dwType == RIM_TYPEMOUSE && (raw.data.mouse.usButtonFlags & RI_MOUSE_WHEEL)) {
            if (!g_logged.exchange(true)) mtlog::write("Mouse wheel seen.");
            const auto now = GetTickCount64();
            g_moved.store(now, std::memory_order_relaxed);
            if (claim_movement(input, static_cast<SHORT>(raw.data.mouse.usButtonData))) {
                g_moved_claimed.store(now, std::memory_order_relaxed);
                raw.data.mouse.usButtonFlags &= static_cast<USHORT>(~RI_MOUSE_WHEEL);
                raw.data.mouse.usButtonData = 0;
            }
        }
    }
    g_in_flight.fetch_sub(1, std::memory_order_acq_rel);
    return result;
}

} // namespace

bool install() {
    if (g_target) return true;
    void* target{};
    auto status = MH_CreateHookApiEx(L"user32", "GetRawInputData", reinterpret_cast<void*>(&get_raw_input_data_hook),
        reinterpret_cast<void**>(&g_original), &target);
    if (status == MH_OK) {
        status = MH_EnableHook(target);
        if (status != MH_OK) MH_RemoveHook(target);
    }
    if (status == MH_OK) g_target = target;
    mtlog::writef("Mouse wheel hook: %s.", status == MH_OK ? "installed" : MH_StatusToString(status));
    return status == MH_OK;
}

bool uninstall() {
    claim(0);
    if (!g_target) return true;
    if (MH_DisableHook(g_target) != MH_OK) return false;
    for (int i = 0; i < 100 && g_in_flight.load(std::memory_order_acquire) != 0; ++i) Sleep(10);
    Sleep(50); // a thread may be just before or after the counter
    if (g_in_flight.load(std::memory_order_acquire) != 0) return false;
    MH_RemoveHook(g_target);
    g_target = nullptr;
    return true;
}

void claim(std::uint16_t directions) noexcept {
    g_claimed.store(directions, std::memory_order_relaxed);
    if (!directions) g_flicked.store(0, std::memory_order_relaxed);
}

std::uint16_t take() noexcept { return g_flicked.exchange(0, std::memory_order_relaxed); }

std::uint16_t echo_buttons() noexcept { return echo(g_moved.load(std::memory_order_relaxed), GetTickCount64()); }

std::uint16_t claimed_echo_buttons() noexcept { return echo(g_moved_claimed.load(std::memory_order_relaxed), GetTickCount64()); }

} // namespace wheel
