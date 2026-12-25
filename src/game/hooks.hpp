#pragma once

#include "core/platform.hpp"

#include <cstdint>
#include <type_traits>

// Replaces functions of the game by the mod's own. MinHook on Windows, the host's detours on PengVIn.
namespace hooks {

// A function of the mod called by the game, or the other way round, must use the game's calling convention. On Windows
// there is only one; on Linux the compiler would take any other without a word, and the arguments would be garbage.
template<typename F> struct IsGameCall : std::false_type {};
template<typename R, typename... A> struct IsGameCall<R(MT_GAMECALL*)(A...)> : std::true_type {};

// The address as a handle, or null and the reason in the log. `original` is set before the hook can run.
// On Windows this only prepares the hook, and the game's code is unchanged until queue() and apply(). On PengVIn it is in
// at once, before the game runs, and stays: there the two do nothing.
void* install_raw(const char* name, std::uintptr_t address, void* detour, void** original);

template<typename F>
void* install(const char* name, std::uintptr_t address, std::type_identity_t<F> detour, F* original) {
    static_assert(IsGameCall<F>::value, "hooks need MT_GAMECALL");
    return install_raw(name, address, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original));
}

// Puts a prepared hook into the game's code, or takes it out, with the next apply(). Null is fine.
bool queue(void* hook, bool on);
// All that is queued in one go: MinHook stops every thread of the game each time.
bool apply();
[[nodiscard]] bool switchable() noexcept; // whether the two do anything

// First disable, then wait until no thread is inside, then remove. Null is fine.
bool disable(void* hook);
void remove(void* hook);

} // namespace hooks
