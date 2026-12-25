#include "platform/windows/start.hpp"

#include "core/log.hpp"
#include "core/memory.hpp"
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

// Loaded from a runner's mods folder the mod is there before the game: wait until the game has set up its
// input and its entity types. False when the mod is unloaded first.
bool wait_for_game(HANDLE unload, memory::Image& image) {
    const auto game = config_copy().game;
    constexpr ULONGLONG kExpected = 120000; // ms; by then a game that is there has been found
    const auto began = GetTickCount64();
    bool waited = false, told = false;
    for (;;) {
        if (!image.base) image = memory::find_game_image(game.image_timestamp, game.image_size);
        std::uintptr_t game_input{};
        std::uint32_t types{};
        if (image.base && image.text_start && memory::read(image.base + game.gameinput_global_rva, game_input) && game_input &&
            memory::read(image.base + game.component_count_rva, types) && types) break;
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
    memory::Image image;
    if (!wait_for_game(unload_event, image) || !install(image)) return false;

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
