#pragma once

#include <filesystem>
#include <string_view>

namespace mtlog {

// %LOCALAPPDATA%\gta6-mt, created on first use. mt.ini and mt.log live here.
std::filesystem::path data_directory();
void write(std::string_view message);
void writef(const char* format, ...);

} // namespace mtlog
