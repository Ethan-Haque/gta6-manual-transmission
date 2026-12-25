#pragma once

#include <filesystem>
#include <string_view>

namespace mtlog {

// %LOCALAPPDATA%\gta6-mt, created on first use. mt.ini and mt.log live here.
std::filesystem::path data_directory();
void start(); // before the first line: begins a new file when the old one, kept as mt.old.log, has become long
void write(std::string_view message);
void writef(const char* format, ...);

} // namespace mtlog
