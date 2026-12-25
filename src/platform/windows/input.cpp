#include "input/input.hpp"

#include <Windows.h>
#include <Xinput.h>

namespace input {

bool game_has_focus() noexcept {
    DWORD pid{};
    const HWND foreground = GetForegroundWindow();
    return foreground && GetWindowThreadProcessId(foreground, &pid) && pid == GetCurrentProcessId();
}

bool key_down(int virtual_key) noexcept { return (GetAsyncKeyState(virtual_key) & 0x8000) != 0; }

bool read_system_pad(SystemPad& pad) {
    // XInputGetState on an empty slot is slow, so probe empty slots only every second.
    static DWORD next_probe = 0;
    static int last_slot = -1;
    const DWORD now = GetTickCount();
    for (DWORD slot = 0; slot < XUSER_MAX_COUNT; ++slot) {
        if (last_slot >= 0 && static_cast<int>(slot) != last_slot) continue;
        if (last_slot < 0 && now < next_probe) break;
        XINPUT_STATE state{};
        if (XInputGetState(slot, &state) == ERROR_SUCCESS) {
            last_slot = static_cast<int>(slot);
            pad = {state.Gamepad.wButtons, state.Gamepad.bLeftTrigger, state.Gamepad.bRightTrigger};
            return true;
        }
        if (last_slot >= 0) { last_slot = -1; break; }
    }
    if (last_slot < 0 && now >= next_probe) next_probe = now + 1000;
    return false;
}

} // namespace input
