#include "game/hooks.hpp"

#include "core/log.hpp"
#include "platform/pengvin/host.hpp"

namespace hooks {

// If this breaks, install() would take functions with the wrong calling convention.
static_assert(!IsGameCall<void (*)(int)>::value && IsGameCall<void (MT_GAMECALL*)(int)>::value);

void* install_raw(const char* name, std::uintptr_t address, void* detour, void** original) {
    if (!address) return nullptr;
    const auto& api = pengvin::host().hooks;
    const bool ok = api.install_detour(api.ctx, address, nullptr, 0, reinterpret_cast<std::uintptr_t>(detour),
        reinterpret_cast<std::uintptr_t*>(original));
    mtlog::writef("%s hook: %s.", name, ok ? "installed" : "refused by PengVIn (another mod may have it)");
    return ok ? reinterpret_cast<void*>(address) : nullptr;
}

// The detours went in before the game ran. Changing them later could hit a thread that is in that code.
bool queue(void*, bool) { return true; }
bool apply() { return true; }
bool switchable() noexcept { return false; }

// Never used: PengVIn keeps every mod loaded until the game ends, and then takes the detours out itself.
bool disable(void*) { return true; }
void remove(void* hook) {
    const auto& api = pengvin::host().hooks;
    if (hook) api.remove_detour(api.ctx, reinterpret_cast<std::uintptr_t>(hook));
}

} // namespace hooks
