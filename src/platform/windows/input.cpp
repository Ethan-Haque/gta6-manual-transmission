#include "input/input.hpp"

#include <Windows.h>
#include <Xinput.h>

#include <vector>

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

// The runners hand the pad on as an Xbox one, so Windows is asked what is plugged in. Also finds one that a tool such as
// DS4Windows shows as an Xbox controller, unless it hides the real one.
bool playstation_pad() noexcept {
    constexpr DWORD kSony = 0x054C, kEvery = 2000; // ms
    constexpr USHORT kDesktopPage = 0x01, kJoystick = 0x04, kGamepad = 0x05;
    static bool found = false, asked = false;
    static DWORD asked_at = 0;
    const DWORD now = GetTickCount();
    if (asked && now - asked_at < kEvery) return found;
    asked = true;
    asked_at = now;
    UINT count = 0;
    if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0) return found;
    std::vector<RAWINPUTDEVICELIST> devices(count);
    count = count ? GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST)) : 0;
    if (count == static_cast<UINT>(-1)) return found; // changed meanwhile: next time
    found = false;
    for (UINT i = 0; i < count && !found; ++i) {
        if (devices[i].dwType != RIM_TYPEHID) continue;
        RID_DEVICE_INFO info{};
        UINT size = info.cbSize = sizeof(info);
        if (GetRawInputDeviceInfoW(devices[i].hDevice, RIDI_DEVICEINFO, &info, &size) == static_cast<UINT>(-1)) continue;
        found = info.hid.dwVendorId == kSony && info.hid.usUsagePage == kDesktopPage &&
            (info.hid.usUsage == kJoystick || info.hid.usUsage == kGamepad);
    }
    return found;
}

} // namespace input
