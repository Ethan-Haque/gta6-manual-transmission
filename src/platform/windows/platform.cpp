#include "core/platform.hpp"

#include <Windows.h>
#include <ShlObj.h>

#include <cstring>

extern "C" IMAGE_DOS_HEADER __ImageBase; // this DLL

namespace platform {

std::uint64_t now_ms() noexcept { return GetTickCount64(); }

double seconds() noexcept {
    LARGE_INTEGER now{}, frequency{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    return static_cast<double>(now.QuadPart) / static_cast<double>(frequency.QuadPart);
}

LocalTime local_time() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    LocalTime out;
    out.date.tm_year = now.wYear - 1900;
    out.date.tm_mon = now.wMonth - 1;
    out.date.tm_mday = now.wDay;
    out.date.tm_hour = now.wHour;
    out.date.tm_min = now.wMinute;
    out.date.tm_sec = now.wSecond;
    out.milliseconds = now.wMilliseconds;
    return out;
}

std::filesystem::path data_directory() {
    PWSTR local{};
    std::filesystem::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) path = local;
    CoTaskMemFree(local);
    if (path.empty()) path = std::filesystem::temp_directory_path();
    path /= L"gta6-mt";
    std::error_code error;
    std::filesystem::create_directories(path, error);
    return path;
}

std::FILE* open_log(const std::filesystem::path& path) { return _wfsopen(path.c_str(), L"a", _SH_DENYWR); }

unsigned long replace_file(const std::filesystem::path& fresh, const std::filesystem::path& path) {
    return MoveFileExW(fresh.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : GetLastError();
}

Font font(const char* file) {
    char windows[MAX_PATH]{};
    GetWindowsDirectoryA(windows, MAX_PATH);
    std::string path = std::string(windows) + "\\Fonts\\" + file;
    if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) return {};
    return {path, {}};
}

// Tells after a hot reload which build is running.
std::string build_time() {
    const auto* base = reinterpret_cast<const std::uint8_t*>(&__ImageBase);
    const std::time_t linked = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + __ImageBase.e_lfanew)->FileHeader.TimeDateStamp;
    std::tm local{};
    char text[32]{};
    if (localtime_s(&local, &linked) == 0) std::strftime(text, sizeof(text), "%b %d, %H:%M:%S", &local);
    return text;
}

std::string program() {
    char path[MAX_PATH]{}, local[MAX_PATH]{};
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    // LARP and LMB have the same file name, so the usual folder is told too, without the user's name in front.
    const auto length = GetEnvironmentVariableA("LOCALAPPDATA", local, MAX_PATH);
    if (length && length < MAX_PATH && _strnicmp(path, local, length) == 0 && path[length] == '\\')
        return std::string("%LOCALAPPDATA%") + (path + length);
    const char* const name = std::strrchr(path, '\\');
    return name ? name + 1 : path;
}

// LMB does. LARP's program has the same name, but only LMB keeps its settings in lmb.toml, beside its launcher: one folder
// above the program.
bool centred_menus() {
    wchar_t path[MAX_PATH]{};
    const auto length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!length || length == MAX_PATH) return false;
    const auto folder = std::filesystem::path(path).parent_path();
    std::error_code error;
    return std::filesystem::exists(folder / "lmb.toml", error) || std::filesystem::exists(folder.parent_path() / "lmb.toml", error);
}

} // namespace platform
