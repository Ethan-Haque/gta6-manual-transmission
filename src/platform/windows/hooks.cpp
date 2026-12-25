#include "game/hooks.hpp"

#include "core/log.hpp"

#include <Windows.h>
#include <MinHook.h>

namespace hooks {

void* install_raw(const char* name, std::uintptr_t address, void* detour, void** original) {
    if (!address) return nullptr;
    auto* const target = reinterpret_cast<void*>(address);
    auto status = MH_CreateHook(target, detour, original);
    if (status == MH_OK) {
        status = MH_EnableHook(target);
        if (status != MH_OK) MH_RemoveHook(target);
    }
    mtlog::writef("%s hook: %s.", name, status == MH_OK ? "installed" : MH_StatusToString(status));
    return status == MH_OK ? target : nullptr;
}

bool disable(void* hook) { return !hook || MH_DisableHook(hook) == MH_OK; }

void remove(void* hook) { if (hook) MH_RemoveHook(hook); }

} // namespace hooks
