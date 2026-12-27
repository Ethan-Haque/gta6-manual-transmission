#pragma once

#include "trans/trigger_feel.hpp"

#include <cstdint>

// The adaptive gas trigger of a DualSense. Only PengVIn brings the game's trigger effects to the controller, so only there
// can the mod add its own (src/platform/pengvin/trigger_effects.cpp). Elsewhere nothing here does anything.
namespace trigger_effects {

// Before the game runs. `slot_rva` is where the game keeps the function that gets its effects, `handler_rva` that function.
bool install(std::uintptr_t image_base, std::uint32_t slot_rva, std::uint32_t handler_rva);
// Takes the gas trigger from the game and gives it this effect. Refresh it: after half a second without a call the game has it back.
void set(const trans::TriggerEffect& effect) noexcept;
void release() noexcept; // back to the game, with the effect it wanted last

} // namespace trigger_effects
