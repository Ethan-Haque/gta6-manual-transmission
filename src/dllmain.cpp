#include "core/log.hpp"
#include "mod.hpp"

#include <Windows.h>

namespace {
HMODULE g_module{};
HANDLE g_unload_event{};

DWORD WINAPI main_thread(LPVOID) {
    if (mod::start()) {
        WaitForSingleObject(g_unload_event, INFINITE);
        if (!mod::stop()) {
            mtlog::write("Could not unhook cleanly; the DLL stays loaded (harmless, but restart the game before injecting again).");
            return 0;
        }
    } else {
        mtlog::write("Start-up failed; unloading. See the messages above.");
        mod::stop();
    }
    CloseHandle(g_unload_event);
    FreeLibraryAndExitThread(g_module, 0);
}
} // namespace

// Called by `mt-inject detach` through CreateRemoteThread.
extern "C" DWORD WINAPI MtUnload(LPVOID) {
    if (g_unload_event) SetEvent(g_unload_event);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        g_unload_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (const HANDLE thread = CreateThread(nullptr, 0, main_thread, nullptr, 0, nullptr)) CloseHandle(thread);
    }
    return TRUE;
}
