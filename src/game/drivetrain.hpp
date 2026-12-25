#pragma once

#include "config.hpp"
#include "core/field_spec.hpp"
#include "re/scanner.hpp"

#include <cstdint>
#include <optional>

// Reads and writes drivetrain fields of the player's vehicle at the locations in mt.ini.
namespace drivetrain {

std::uintptr_t address_of(std::uintptr_t vehicle_object, const FieldSpec& spec) noexcept;
std::optional<double> read(std::uintptr_t vehicle_object, const FieldSpec& spec) noexcept;
bool write(std::uintptr_t vehicle_object, const FieldSpec& spec, double value) noexcept;

// Copies the vehicle object and each of its components for the scanner.
re::Snapshot snapshot(std::uintptr_t vehicle_object, const GameAddresses& addresses);

} // namespace drivetrain
