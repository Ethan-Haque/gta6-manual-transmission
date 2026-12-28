// mt-inject: loads GTA6-Manual-Transmission.dll into the runner that has the game (runners.hpp), or unloads it again.
//   mt-inject                 attach to the only running runner
//   mt-inject list            list the running ones
//   mt-inject attach <pid>
//   mt-inject detach [pid]
//   mt-inject reload [pid]    swap the loaded mod for the DLL next to mt-inject.exe
// The game gets a copy of the DLL, so the build can replace the original at any time.
#include "injector/runners.hpp"

#include <Windows.h>
#include <TlHelp32.h>

#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kDllName[] = L"GTA6-Manual-Transmission.dll";

struct GameProcess {
    DWORD pid{};
    std::wstring name;
};

bool has_module(DWORD pid, const wchar_t* name) {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W module{sizeof(module)};
    bool found = false;
    for (BOOL more = Module32FirstW(snapshot, &module); more && !found; more = Module32NextW(snapshot, &module))
        found = _wcsicmp(module.szModule, name) == 0;
    CloseHandle(snapshot);
    return found;
}

bool holds_game(const PROCESSENTRY32W& entry) {
    if (!runners::is_runner(entry.szExeFile)) return false;
    return _wcsicmp(entry.szExeFile, runners::kDarner.data()) != 0 || has_module(entry.th32ProcessID, runners::kDarnerLibrary.data());
}

std::vector<GameProcess> game_processes() {
    std::vector<GameProcess> found;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return found;
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
        if (holds_game(entry)) found.push_back({entry.th32ProcessID, entry.szExeFile});
    CloseHandle(snapshot);
    return found;
}

std::filesystem::path dll_path() {
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    return std::filesystem::path(self).parent_path() / kDllName;
}

struct LoadedMod {
    HMODULE module{};
    std::filesystem::path path;
};

// The mod in the game, whether a runner's mods folder or mt-inject loaded it: under its name or as gta6_mt-<number>.dll.
LoadedMod loaded_mod(DWORD pid) {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE) return {};
    MODULEENTRY32W module{sizeof(module)};
    LoadedMod found;
    for (BOOL more = Module32FirstW(snapshot, &module); more; more = Module32NextW(snapshot, &module))
        if (_wcsicmp(module.szModule, kDllName) == 0 || _wcsnicmp(module.szModule, L"gta6_mt-", 8) == 0) {
            found = {module.hModule, module.szExePath};
            break;
        }
    CloseHandle(snapshot);
    return found;
}

// Copies the DLL to where the game may keep it open, and deletes earlier copies that are no longer loaded.
std::filesystem::path copy_for_game(const std::filesystem::path& dll) {
    wchar_t local[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) return {};
    const auto directory = std::filesystem::path(local) / L"gta6-mt" / L"dev";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    std::vector<std::filesystem::path> old;
    for (const auto& entry : std::filesystem::directory_iterator(directory, error))
        if (entry.path().filename().wstring().rfind(L"gta6_mt-", 0) == 0) old.push_back(entry.path());
    for (const auto& path : old) std::filesystem::remove(path, error); // fails for one still loaded
    const auto copy = directory / (L"gta6_mt-" + std::to_wstring(GetTickCount64()) + L".dll");
    error.clear();
    std::filesystem::copy_file(dll, copy, error);
    return error ? std::filesystem::path{} : copy;
}

bool run_remote(HANDLE process, LPTHREAD_START_ROUTINE start, void* argument, DWORD& exit_code) {
    const HANDLE thread = CreateRemoteThread(process, nullptr, 0, start, argument, 0, nullptr);
    if (!thread) return false;
    WaitForSingleObject(thread, 15000);
    GetExitCodeThread(thread, &exit_code);
    CloseHandle(thread);
    return true;
}

int attach(DWORD pid) {
    const auto path = dll_path();
    if (!std::filesystem::exists(path)) {
        std::fwprintf(stderr, L"%ls not found next to mt-inject.exe\n", path.c_str());
        return 1;
    }
    if (loaded_mod(pid).module) {
        std::fwprintf(stderr, L"Already loaded in %lu. Use: mt-inject reload %lu\n", pid, pid);
        return 1;
    }
    const HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
        PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!process) {
        std::fwprintf(stderr, L"OpenProcess(%lu) failed: %lu. Run as the same user (or as administrator).\n", pid, GetLastError());
        return 1;
    }
    const auto copy = copy_for_game(path);
    if (copy.empty()) {
        std::fwprintf(stderr, L"Could not copy %ls to %%LOCALAPPDATA%%\\gta6-mt\\dev.\n", path.c_str());
        CloseHandle(process);
        return 1;
    }
    const std::wstring text = copy.wstring();
    const SIZE_T bytes = (text.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD exit_code{};
    const bool ok = remote && WriteProcessMemory(process, remote, text.c_str(), bytes, nullptr) &&
        run_remote(process, reinterpret_cast<LPTHREAD_START_ROUTINE>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW")), remote, exit_code);
    if (remote) VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(process);
    if (!ok || !loaded_mod(pid).module) {
        std::fwprintf(stderr, L"Injection into %lu failed (%lu).\n", pid, GetLastError());
        return 1;
    }
    std::wprintf(L"Loaded into %lu. Log: %%LOCALAPPDATA%%\\gta6-mt\\mt.log\n", pid);
    return 0;
}

std::uint32_t link_time(const IMAGE_DOS_HEADER* image) {
    return reinterpret_cast<const IMAGE_NT_HEADERS64*>(reinterpret_cast<const std::uint8_t*>(image) + image->e_lfanew)
        ->FileHeader.TimeDateStamp;
}

int detach(DWORD pid) {
    const auto mod = loaded_mod(pid);
    if (!mod.module) {
        std::fwprintf(stderr, L"The mod is not loaded in %lu.\n", pid);
        return 1;
    }
    // MtUnload's offset in our own copy of the DLL equals its offset in the game process. It must be the
    // very file the game loaded: in another build the function is somewhere else.
    const HMODULE local = LoadLibraryExW(mod.path.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    const auto local_export = local ? reinterpret_cast<std::uintptr_t>(GetProcAddress(local, "MtUnload")) : 0;
    if (!local_export) {
        std::fwprintf(stderr, L"Could not find MtUnload in %ls.\n", mod.path.c_str());
        if (local) FreeLibrary(local);
        return 1;
    }
    const auto offset = local_export - reinterpret_cast<std::uintptr_t>(local);
    const auto local_time = link_time(reinterpret_cast<const IMAGE_DOS_HEADER*>(local));
    FreeLibrary(local);
    const HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
        PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!process) {
        std::fwprintf(stderr, L"OpenProcess(%lu) failed: %lu.\n", pid, GetLastError());
        return 1;
    }
    std::uint8_t header[0x400]{};
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(header);
    if (!ReadProcessMemory(process, mod.module, header, sizeof(header), nullptr) || dos->e_lfanew < 0 ||
        dos->e_lfanew > static_cast<LONG>(sizeof(header) - sizeof(IMAGE_NT_HEADERS64)) || link_time(dos) != local_time) {
        std::fwprintf(stderr, L"%ls changed after the game loaded it. Restart the game.\n", mod.path.c_str());
        CloseHandle(process);
        return 1;
    }
    DWORD exit_code{};
    const bool ok = run_remote(process,
        reinterpret_cast<LPTHREAD_START_ROUTINE>(reinterpret_cast<std::uintptr_t>(mod.module) + offset), nullptr, exit_code);
    CloseHandle(process);
    if (!ok) {
        std::fwprintf(stderr, L"Unload request failed (%lu).\n", GetLastError());
        return 1;
    }
    for (int i = 0; i < 150 && loaded_mod(pid).module; ++i) Sleep(100); // each hook may wait 5 s for a quiet moment
    if (loaded_mod(pid).module) {
        std::fwprintf(stderr, L"Unload requested, but the DLL is still loaded. Check mt.log.\n");
        return 1;
    }
    std::wprintf(L"Unloaded from %lu.\n", pid);
    return 0;
}

int reload(DWORD pid) {
    if (!std::filesystem::exists(dll_path())) {
        std::fwprintf(stderr, L"%ls not found next to mt-inject.exe\n", dll_path().c_str());
        return 1;
    }
    if (loaded_mod(pid).module)
        if (const int failed = detach(pid)) return failed;
    return attach(pid);
}

DWORD only_game_process() {
    const auto games = game_processes();
    if (games.size() == 1) return games[0].pid;
    if (games.empty()) {
        std::fwprintf(stderr, L"The game is not running. Looked for:");
        for (const auto program : runners::kPrograms) std::fwprintf(stderr, L" %ls", program.data());
        std::fwprintf(stderr, L"\nWith another runner, pass its PID: mt-inject attach <pid>\n");
    } else {
        std::fwprintf(stderr, L"Several are running: pass a PID.\n");
        for (const auto& game : games) std::fwprintf(stderr, L"%lu  %ls\n", game.pid, game.name.c_str());
    }
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    const std::wstring command = argc > 1 ? argv[1] : L"attach";
    DWORD pid = argc > 2 ? static_cast<DWORD>(std::wcstoul(argv[2], nullptr, 10)) : 0;
    if (command == L"list") {
        for (const auto& game : game_processes()) std::wprintf(L"%lu  %ls\n", game.pid, game.name.c_str());
        return 0;
    }
    if (command == L"attach" || command == L"detach" || command == L"reload") {
        if (!pid) pid = only_game_process();
        if (!pid) return 1;
        return command == L"attach" ? attach(pid) : command == L"detach" ? detach(pid) : reload(pid);
    }
    std::fwprintf(stderr, L"usage: mt-inject [list | attach [pid] | detach [pid] | reload [pid]]\n");
    return 2;
}
