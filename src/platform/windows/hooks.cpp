#include "game/hooks.hpp"

#include "core/log.hpp"

#include <Windows.h>
#include <MinHook.h>

namespace hooks {

void* install_raw(const char* name, std::uintptr_t address, void* detour, void** original) {
    if (!address) return nullptr;
    auto* const target = reinterpret_cast<void*>(address);
    const auto status = MH_CreateHook(target, detour, original);
    mtlog::writef("%s hook: %s.", name, status == MH_OK ? "ready" : MH_StatusToString(status));
    return status == MH_OK ? target : nullptr;
}

bool queue(void* hook, bool on) { return !hook || (on ? MH_QueueEnableHook(hook) : MH_QueueDisableHook(hook)) == MH_OK; }

bool apply() {
    const auto status = MH_ApplyQueued();
    if (status != MH_OK) mtlog::writef("Could not change the hooks: %s.", MH_StatusToString(status));
    return status == MH_OK;
}

bool switchable() noexcept { return true; }

bool disable(void* hook) {
    if (!hook) return true;
    const auto status = MH_DisableHook(hook);
    return status == MH_OK || status == MH_ERROR_DISABLED;
}

void remove(void* hook) { if (hook) MH_RemoveHook(hook); }

} // namespace hooks
