#include "core/platform.hpp"

#include "hud/free_fonts.hpp"
#include "platform/pengvin/host.hpp"

#include <sys/stat.h>

#include <cerrno>
#include <chrono>

namespace platform {
namespace {
std::filesystem::path mod_directory() { return pengvin::text(pengvin::host().mod_dir); }
}

std::uint64_t now_ms() noexcept {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

double seconds() noexcept {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

LocalTime local_time() {
    timespec now{};
    clock_gettime(CLOCK_REALTIME, &now);
    LocalTime out;
    localtime_r(&now.tv_sec, &out.date);
    out.milliseconds = static_cast<int>(now.tv_nsec / 1000000);
    return out;
}

std::filesystem::path data_directory() {
    std::filesystem::path path = pengvin::text(pengvin::host().data_dir);
    std::error_code error;
    if (path.empty()) path = std::filesystem::temp_directory_path(error) / "gta6-mt";
    std::filesystem::create_directories(path, error);
    return path;
}

std::FILE* open_log(const std::filesystem::path& path) { return std::fopen(path.c_str(), "ae"); }

unsigned long replace_file(const std::filesystem::path& fresh, const std::filesystem::path& path) {
    return std::rename(fresh.c_str(), path.c_str()) == 0 ? 0 : static_cast<unsigned long>(errno);
}

std::string font_path(const char* file) {
    const auto path = mod_directory() / "fonts" / theme::free_font(file);
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) ? path.string() : std::string{};
}

// When the library was written: a build stamp of this file alone would not change with the others.
std::string build_time() {
    struct stat info{};
    std::tm local{};
    char text[32]{};
    if (stat((mod_directory() / "libgta6_mt.so").c_str(), &info) == 0 && localtime_r(&info.st_mtime, &local))
        std::strftime(text, sizeof(text), "%b %d, %H:%M:%S", &local);
    return text;
}

std::string program() {
    std::error_code error;
    return "PengVIn, " + std::filesystem::read_symlink("/proc/self/exe", error).filename().string();
}

} // namespace platform
