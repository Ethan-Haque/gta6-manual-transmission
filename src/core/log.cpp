#include "core/log.hpp"

#include "core/platform.hpp"

#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace mtlog {
namespace {
std::mutex g_mutex;
std::FILE* g_file{};
constexpr std::uintmax_t kLongLog = 1024 * 1024; // bytes
} // namespace

std::filesystem::path data_directory() {
    static const std::filesystem::path directory = platform::data_directory();
    return directory;
}

void start() {
    std::lock_guard lock(g_mutex);
    const auto path = data_directory() / "mt.log";
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (g_file || error || size < kLongLog) return;
    platform::replace_file(path, data_directory() / "mt.old.log"); // if it fails the old one goes on
}

void write(std::string_view message) {
    std::lock_guard lock(g_mutex);
    if (!g_file) {
        g_file = platform::open_log(data_directory() / "mt.log");
        if (!g_file) return;
    }
    const auto now = platform::local_time();
    std::fprintf(g_file, "%04d-%02d-%02d %02d:%02d:%02d.%03d  %.*s\n", now.date.tm_year + 1900, now.date.tm_mon + 1,
        now.date.tm_mday, now.date.tm_hour, now.date.tm_min, now.date.tm_sec, now.milliseconds,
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
