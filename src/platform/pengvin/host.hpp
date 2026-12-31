#pragma once

#include "input/key_route.hpp"

#include <pengvin_mod.h>

#include <cstdint>
#include <string>

// What the files of the PengVIn version share. PengVIn is a native Linux program; it calls the mod through the
// functions in entry.cpp and does for it what MinHook, SEH, GameInput hooks and DX12 do on Windows.
// SDK: third_party/pengvin/pengvin_mod.h.
namespace pengvin {

// Set once in the entry, before anything else runs, and valid as long as the process.
void set_host(const pengvin_host_api_t* host) noexcept;
[[nodiscard]] const pengvin_host_api_t& host() noexcept;
[[nodiscard]] std::uint32_t pad_extras(std::uint32_t slot) noexcept; // PENGVIN_PAD_EXTRA_*, 0 from a PengVIn without them
[[nodiscard]] std::string text(pengvin_utf8_t value);
void say(pengvin_log_level_t level, const std::string& message); // to PengVIn's log and ours

// How much of the mod is switched on, see kPengvinStages in config.hpp.
enum Stage { kLook = 1, kDrive = 2, kDraw = 3, kKeyboard = 4 };
void set_stage(int stage) noexcept;
[[nodiscard]] int stage() noexcept;

// natives.cpp. False after the tick has faulted: it may have left a lock behind, so nothing of the mod may run again.
[[nodiscard]] bool healthy() noexcept;
void run_tick();

// --- PengVIn's callbacks ---
using input::KeySet;
void claim_driving_keys(const KeySet& keys) noexcept; // keep these from the game
void claim_menu_keys(bool on) noexcept;
bool on_key(std::uint8_t vk, bool down, bool repeat) noexcept;
void release_walk_key(std::uint8_t vk) noexcept; // at every release, whatever else works, so that none is left held
bool on_mouse(std::uint8_t buttons, std::int32_t wheel) noexcept;
std::uint32_t on_gamepad(std::uint32_t slot, bool connected, pengvin_pad_t* pad) noexcept; // what PengVIn is to take away
void release_camera_key() noexcept; // at every reading, whatever else works, so that the key is never left held
int pad_slot() noexcept; // of the controller in use, -1 for none
void draw(const pengvin_overlay_t* surface);

} // namespace pengvin
