#include "core/log.hpp"

#include <Windows.h>
#include <ShlObj.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace mtlog {
namespace {
std::mutex g_mutex;
FILE* g_file{};
} // namespace

std::filesystem::path data_directory() {
    static const std::filesystem::path directory = [] {
        PWSTR local{};
        std::filesystem::path path;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) path = local;
        CoTaskMemFree(local);
        if (path.empty()) path = std::filesystem::temp_directory_path();
        path /= L"gta6-mt";
        std::error_code error;
        std::filesystem::create_directories(path, error);
        return path;
    }();
    return directory;
}

void write(std::string_view message) {
    std::lock_guard lock(g_mutex);
    if (!g_file) {
        g_file = _wfsopen((data_directory() / L"mt.log").c_str(), L"a", _SH_DENYWR);
        if (!g_file) return;
    }
    SYSTEMTIME now{};
    GetLocalTime(&now);
    std::fprintf(g_file, "%04u-%02u-%02u %02u:%02u:%02u.%03u  %.*s\n", now.wYear, now.wMonth, now.wDay,
        now.wHour, now.wMinute, now.wSecond, now.wMilliseconds,
        static_cast<int>(message.size()), message.data());
    std::fflush(g_file);
}

void writef(const char* format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    write(text);
}

} // namespace mtlog
