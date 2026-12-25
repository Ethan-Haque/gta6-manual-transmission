#pragma once

#include <cstdint>
#include <ctime>
#include <cstdio>
#include <filesystem>
#include <span>
#include <string>

// What differs between the Windows runners and PengVIn, a native Linux program. The implementation is in
// src/platform/<system>/platform.cpp.

// The game is Windows code on both: everything it calls, and everything of it that is called, needs this.
#ifdef _WIN32
#define MT_GAMECALL
#else
#define MT_GAMECALL __attribute__((ms_abi))
#endif

namespace platform {

#ifdef _WIN32
// The runner turns the keyboard and the mouse wheel into pad buttons (runner_keys.hpp, wheel::echo).
constexpr bool kKeysBecomeButtons = true;
#else
constexpr bool kKeysBecomeButtons = false;
#endif

std::uint64_t now_ms() noexcept;  // since some start, never backwards
double seconds() noexcept;        // the same, finer
struct LocalTime { std::tm date{}; int milliseconds{}; };
LocalTime local_time();

// Where mt.ini and mt.log live, created if missing.
std::filesystem::path data_directory();
std::FILE* open_log(const std::filesystem::path& path); // for appending
// Puts `fresh` in the place of `path` in one step. 0, or the system's error code.
unsigned long replace_file(const std::filesystem::path& fresh, const std::filesystem::path& path);
// A font by the name of its file in Windows: a file there, one inside the library on Linux. Both empty if there is none.
struct Font { std::string path; std::span<const unsigned char> data; };
Font font(const char* file);
std::string build_time();
std::string program(); // for the log, which players share: nothing that tells their name

} // namespace platform
