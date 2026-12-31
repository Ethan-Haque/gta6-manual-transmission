#include "platform/pengvin/host.hpp"

#include "config.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/entity.hpp"
#include "game/natives.hpp"
#include "game/physics_hook.hpp"
#include "game/trigger_effects.hpp"
#include "hud/overlay.hpp"
#include "mod.hpp"

#include <cstdio>
#include <exception>

namespace pengvin {
namespace {

// Everything up to ABI 1.6; the parts added later are not used.
constexpr std::size_t kNeededHost = offsetof(pengvin_host_api_t, phone);

bool refuse(const std::string& reason) {
    say(PENGVIN_LOG_ERROR, "Manual Transmission is not loaded: " + reason);
    return false;
}

// Stage 1: tells whether the ways into the game work, and changes nothing.
void look() {
    static bool first = true;
    if (first) mtlog::write("The tick runs.");
    first = false;
    const auto natives_used = mod::config_copy().natives;
    const auto ped = natives::invoke<natives::Guid>(natives_used.player_ped, std::int32_t{0});
    if (!ped.valid() || !natives::invoke<bool>(natives_used.entity_exists, ped)) return;
    static natives::Guid last{};
    const auto vehicle = natives::invoke<natives::Guid>(natives_used.vehicle_ped_is_in, ped, false);
    if (vehicle == last) return;
    last = vehicle;
    if (!vehicle.valid()) {
        mtlog::write("Look: the player is on foot.");
        return;
    }
    const auto object = entity::resolve_vehicle(vehicle);
    const auto box = object ? entity::component(object, 16) : 0;
    const auto p = physics_hook::peek(box);
    mtlog::writef("Look: in a vehicle. Object %s, drivetrain %s, gear %d, clutch %.2f, speed %.1f m/s, %u component types.",
        object ? "found" : "NOT FOUND", box ? "found" : "NOT FOUND", p.gear, p.clutch,
        natives::invoke<float>(natives_used.entity_speed, vehicle), entity::component_type_count());
}

void tick_callback(std::uintptr_t, std::uint32_t, double, bool player_ready) {
    // Natives must not be called before the first scripts have run.
    static bool ready = false;
    ready = ready || player_ready;
    if (ready) run_tick();
}

void overlay_callback(std::uintptr_t, const pengvin_overlay_t* surface) {
    if (stage() >= kDraw && healthy() && surface) draw(surface);
}

bool key_callback(std::uintptr_t, std::uint8_t vk, bool down, std::uint16_t repeats, std::uint8_t) {
    if (!down) release_walk_key(vk);
    return stage() >= kKeyboard && healthy() && on_key(vk, down, repeats != 0);
}

bool mouse_callback(std::uintptr_t, std::uint8_t buttons, std::int32_t, std::int32_t, std::int32_t wheel) {
    return stage() >= kKeyboard && healthy() && on_mouse(buttons, wheel);
}

// The pad is changed in place; the returned mask takes more away.
std::uint32_t gamepad_callback(std::uintptr_t, std::uint32_t slot, bool connected, pengvin_pad_t* pad) {
    release_camera_key();
    if (stage() >= kDrive && healthy()) return on_gamepad(slot, connected, pad);
    return 0;
}

void shutdown_callback(std::uintptr_t) {
    if (stage() >= kDrive && healthy()) mod::save_pending();
    mtlog::write("---- stopped ----");
}

bool start(pengvin_mod_callbacks_t* callbacks) {
    use_native_keyboard();
    mod::begin();
    const auto config = mod::config_copy();
    set_stage(config.pengvin_stage);

    const auto image = memory::find_game_image(config.game.image_timestamp, config.game.image_size);
    if (!image.base || !image.text_start) {
        char reason[128];
        std::snprintf(reason, sizeof(reason), "this is another build of the game (0x%08X, wanted 0x%08X).",
            host().title_timestamp, config.game.image_timestamp);
        return refuse(reason);
    }
    // Here every one of them is known to exist, so one that is missing means the code was changed by something else.
    if (const auto names = physics_hook::missing(image); !names.empty())
        return refuse("game code not found: " + names + ".");

    if (stage() == kLook) {
        if (!entity::initialize(image, config.game) || !natives::initialize(image, &look)) return refuse("see mt.log.");
    } else {
        if (stage() < kDraw) mod::without_menu();
        // Before the game runs, so no thread can be in the code that is being changed.
        if (!mod::install(image) || !physics_hook::installed() || !physics_hook::drive_input_installed())
            return refuse("the game's code could not be hooked, see mt.log.");
        if (stage() >= kDraw && !overlay::start()) mtlog::write("Continuing without gauge and menu.");
        if (stage() >= kKeyboard)
            trigger_effects::install(image.base, config.game.pad_effects_slot_rva, config.game.pad_effects_handler_rva);
    }

    callbacks->user = 0;
    callbacks->tick = &tick_callback;
    callbacks->overlay = &overlay_callback;
    callbacks->on_key = &key_callback;
    callbacks->on_mouse = &mouse_callback;
    callbacks->on_gamepad = &gamepad_callback;
    callbacks->shutdown = &shutdown_callback;
    say(PENGVIN_LOG_INFO, "Manual Transmission loaded, stage " + std::to_string(stage()) + " of " +
        std::to_string(kPengvinStages) + ".");
    return true;
}

} // namespace
} // namespace pengvin

extern "C" __attribute__((visibility("default")))
bool pengvin_mod_entry(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks) {
    // Of another ABI not even the log function can be trusted.
    if (!host || !callbacks || host->abi_version != PENGVIN_MOD_ABI_VERSION) {
        std::fprintf(stderr, "Manual Transmission is not loaded: PengVIn's mod ABI is %u, wanted %u.\n",
            host ? host->abi_version : 0u, PENGVIN_MOD_ABI_VERSION);
        return false;
    }
    if (host->size < pengvin::kNeededHost || callbacks->size < sizeof(pengvin_mod_callbacks_t)) {
        if (host->size >= offsetof(pengvin_host_api_t, toast))
            host->log(host->ctx, PENGVIN_LOG_ERROR, PENGVIN_UTF8_LIT("Manual Transmission is not loaded: PengVIn is too old, it needs mod ABI 1.6."));
        return false;
    }
    pengvin::set_host(host);
    try {
        return pengvin::start(callbacks);
    } catch (const std::exception& e) {
        return pengvin::refuse(e.what());
    }
}
