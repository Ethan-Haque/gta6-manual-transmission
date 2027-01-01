#include "platform/windows/start.hpp"

#include "core/image_match.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "core/web.hpp"
#include "game/game_state.hpp"
#include "game/natives.hpp"
#include "game/pad_hook.hpp"
#include "game/physics_hook.hpp"
#include "hud/overlay.hpp"
#include "input/wheel.hpp"
#include "mod.hpp"

#include <Windows.h>

namespace mod {
namespace {

// Whether the process is the game's own program with the runner's code added. Most runners map the game themselves.
bool runs_as_game() {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto game = config_copy().game;
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    return memory::read(base, dos) && dos.e_magic == IMAGE_DOS_SIGNATURE && memory::read(base + dos.e_lfanew, nt) &&
        memory::is_game_image(nt.FileHeader.TimeDateStamp, nt.OptionalHeader.SizeOfImage, game.image_timestamp, game.image_size);
}

// Darner and Tequila's native mode keep a PlayStation controller's Create for themselves, and the menu and the game's own buttons
// need it as View, held, as everywhere else. Both have a setting for that, which they read after they load the mods: Darner at the
// first press of Create, Tequila when its input starts. A choice of the player's stays.
void make_create_view() {
    const wchar_t* setting = nullptr;
    const char* runner = nullptr;
    if (GetModuleHandleW(L"darner_native.dll")) {
        setting = L"DARNER_PS_CREATE_SELECT";
        runner = "Darner";
    } else if (runs_as_game()) {
        setting = L"LARP_PS_CREATE_SELECT";
        runner = "Tequila's native mode";
    } else {
        return;
    }
    wchar_t value[8]{};
    SetLastError(ERROR_SUCCESS);
    if (GetEnvironmentVariableW(setting, value, 8) || GetLastError() != ERROR_ENVVAR_NOT_FOUND) {
        mtlog::writef("%s: %ls is set already; left as it is.", runner, setting);
        return;
    }
    mtlog::writef(SetEnvironmentVariableW(setting, L"1") ? "%s: Create counts as View." : "%s: Create could not be made View; use the touchpad's click.", runner);
}

// Loaded from a runner's mods folder the mod is there before the game: wait until the game has set up its
// input and its entity types. False when the mod is unloaded first.
bool wait_for_game(HANDLE unload, memory::Image& image) {
    const auto game = config_copy().game;
    constexpr ULONGLONG kExpected = 120000; // ms; by then a game that is there has been found
    const auto began = GetTickCount64();
    constexpr ULONGLONG kInputGrace = 5000; // ms; Darner reads the pads itself, and the game never gets a GameInput
    ULONGLONG types_since = 0;
    bool waited = false, told = false;
    for (;;) {
        if (!image.base) image = memory::find_game_image(game.image_timestamp, game.image_size);
        std::uintptr_t game_input{};
        std::uint32_t types{};
        if (image.base && image.text_start && memory::read(image.base + game.component_count_rva, types) && types) {
            if (!types_since) types_since = GetTickCount64();
            if (memory::read(image.base + game.gameinput_global_rva, game_input) && game_input) break;
            if (GetTickCount64() - types_since > kInputGrace) break; // the pad hook asks for one
        }
        if (!waited) mtlog::writef("Waiting for the game (image timestamp 0x%08X).", game.image_timestamp);
        waited = true;
        const bool missing = !image.base && GetTickCount64() - began > kExpected;
        if (missing && !told) mtlog::write("The game was not found. This version of the mod only supports Scarlett 1.0.2.1: "
            "with another build of the game it does nothing.");
        told = told || missing;
        if (WaitForSingleObject(unload, missing ? 10000 : 1000) == WAIT_OBJECT_0) return false; // each look goes through all memory
    }
    return !waited || WaitForSingleObject(unload, 2000) != WAIT_OBJECT_0;
}

} // namespace

bool start(void* unload_event) {
    begin();
    make_create_view();
    memory::Image image;
    if (!wait_for_game(unload_event, image)) return false;
    if (!install(image)) return false;

    // Drawing waits for the world: by then the game has built its pipelines (see renderer::install).
    while (game_state::paused())
        if (WaitForSingleObject(unload_event, 250) == WAIT_OBJECT_0) return true;
    if (!overlay::start()) mtlog::write("Continuing without gauge and menu.");
    return true;
}

bool stop() {
    // Give the car back before unhooking: the next tick runs this, then we wait for it.
    hand_back();
    Sleep(200);
    web::stop();
    if (!overlay::stop()) return false;
    if (!pad_hook::uninstall()) {
        mtlog::write("Pad hook: a call may still be in flight.");
        return false;
    }
    if (!wheel::uninstall()) return false;
    if (!physics_hook::uninstall()) return false;
    if (!natives::shutdown()) return false;
    mtlog::write("---- stopped ----");
    return true;
}

} // namespace mod
