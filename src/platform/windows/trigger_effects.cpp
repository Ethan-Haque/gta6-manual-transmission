#include "game/trigger_effects.hpp"

// The runners do not bring trigger effects to the controller.
namespace trigger_effects {

bool install(std::uintptr_t, std::uint32_t, std::uint32_t) { return false; }
void set(const trans::TriggerEffect&) noexcept {}
void release() noexcept {}
GameEffect game_effect() noexcept { return {}; }

} // namespace trigger_effects
