#pragma once

#include "config.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace dev {

// Copies a car's data, and what it points at, into a file for tools/drive/find_redline.py. Only reads.
// The bytes written, 0 when it failed.
std::size_t dump_car(std::uintptr_t vehicle_object, const GameAddresses& addresses, const std::filesystem::path& path);

} // namespace dev
