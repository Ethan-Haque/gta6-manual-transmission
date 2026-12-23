// mt-inject: loads gta6_mt.dll into vodka.exe, or unloads it again.
//   mt-inject                 attach to the only running vodka.exe
//   mt-inject list            list vodka.exe processes
//   mt-inject attach <pid>
//   mt-inject detach [pid]
#include <Windows.h>
#include <TlHelp32.h>

#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kGameProcess[] = L"vodka.exe";
constexpr wchar_t kDllName[] = L"gta6_mt.dll";

std::vector<DWORD> game_processes() {
    std::vector<DWORD> pids;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return pids;
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
        if (_wcsicmp(entry.szExeFile, kGameProcess) == 0) pids.push_back(entry.th32ProcessID);
    CloseHandle(snapshot);
    return pids;
}

std::filesystem::path dll_path() {
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    return std::filesystem::path(self).parent_path() / kDllName;
}

HMODULE remote_module(DWORD pid, const wchar_t* name) {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE) return nullptr;
    MODULEENTRY32W module{sizeof(module)};
    HMODULE found{};
    for (BOOL more = Module32FirstW(snapshot, &module); more; more = Module32NextW(snapshot, &module))
        if (_wcsicmp(module.szModule, name) == 0) { found = module.hModule; break; }
    CloseHandle(snapshot);
    return found;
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
    if (remote_module(pid, kDllName)) {
        std::fwprintf(stderr, L"Already loaded in %lu. Use: mt-inject detach %lu\n", pid, pid);
        return 1;
    }
    const HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
        PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!process) {
        std::fwprintf(stderr, L"OpenProcess(%lu) failed: %lu. Run as the same user (or as administrator).\n", pid, GetLastError());
        return 1;
    }
    const std::wstring text = path.wstring();
    const SIZE_T bytes = (text.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD exit_code{};
    const bool ok = remote && WriteProcessMemory(process, remote, text.c_str(), bytes, nullptr) &&
        run_remote(process, reinterpret_cast<LPTHREAD_START_ROUTINE>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW")), remote, exit_code);
    if (remote) VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(process);
    if (!ok || !remote_module(pid, kDllName)) {
        std::fwprintf(stderr, L"Injection into %lu failed (%lu).\n", pid, GetLastError());
        return 1;
    }
    std::wprintf(L"Loaded into %lu. Log: %%LOCALAPPDATA%%\\gta6-mt\\mt.log\n", pid);
    return 0;
}

int detach(DWORD pid) {
    const HMODULE remote = remote_module(pid, kDllName);
    if (!remote) {
        std::fwprintf(stderr, L"%ls is not loaded in %lu.\n", kDllName, pid);
        return 1;
    }
    // MtUnload's offset in our own copy of the DLL equals its offset in the game process.
    const HMODULE local = LoadLibraryExW(dll_path().c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    const auto local_export = local ? reinterpret_cast<std::uintptr_t>(GetProcAddress(local, "MtUnload")) : 0;
    if (!local_export) {
        std::fwprintf(stderr, L"Could not find MtUnload in %ls.\n", dll_path().c_str());
        if (local) FreeLibrary(local);
        return 1;
    }
    const auto offset = local_export - reinterpret_cast<std::uintptr_t>(local);
    FreeLibrary(local);
    const HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
        PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    DWORD exit_code{};
    const bool ok = process && run_remote(process,
        reinterpret_cast<LPTHREAD_START_ROUTINE>(reinterpret_cast<std::uintptr_t>(remote) + offset), nullptr, exit_code);
    if (process) CloseHandle(process);
    if (!ok) {
        std::fwprintf(stderr, L"Unload request failed (%lu).\n", GetLastError());
        return 1;
    }
    for (int i = 0; i < 50 && remote_module(pid, kDllName); ++i) Sleep(100);
    if (remote_module(pid, kDllName)) {
        std::fwprintf(stderr, L"Unload requested, but the DLL is still loaded. Check mt.log.\n");
        return 1;
    }
    std::wprintf(L"Unloaded from %lu.\n", pid);
    return 0;
}

DWORD only_game_process() {
    const auto pids = game_processes();
    if (pids.size() == 1) return pids[0];
    std::fwprintf(stderr, pids.empty() ? L"vodka.exe is not running.\n"
                                       : L"Several vodka.exe processes: pass a PID (mt-inject list).\n");
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    const std::wstring command = argc > 1 ? argv[1] : L"attach";
    DWORD pid = argc > 2 ? static_cast<DWORD>(std::wcstoul(argv[2], nullptr, 10)) : 0;
    if (command == L"list") {
        for (const auto p : game_processes()) std::wprintf(L"%lu  %ls\n", p, kGameProcess);
        return 0;
    }
    if (command == L"attach" || command == L"detach") {
        if (!pid) pid = only_game_process();
        if (!pid) return 1;
        return command == L"attach" ? attach(pid) : detach(pid);
    }
    std::fwprintf(stderr, L"usage: mt-inject [list | attach [pid] | detach [pid]]\n");
    return 2;
}
