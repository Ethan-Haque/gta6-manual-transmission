#pragma once

#include "config.hpp"
#include "core/memory.hpp"
#include "game/natives.hpp"

#include <cstdint>

// Vehicle entity and ECS component access. The resolver and component-table layout come
// from GTA6Master's vehicle_spawn.cpp (MIT) for the Scarlett 1.0.2.1 build.
namespace entity {

bool initialize(const memory::Image& image, const GameAddresses& addresses);
[[nodiscard]] bool ready() noexcept;
[[nodiscard]] const memory::Image& image() noexcept;

// Game object for a vehicle GUID, or 0 (not a vehicle, or gone).
std::uintptr_t resolve_vehicle(natives::Guid vehicle) noexcept;
// Number of component types in the ECS table (0 if unreadable).
std::uint32_t component_type_count() noexcept;
// The vehicle's component of `type`, or 0 if it has none.
std::uintptr_t component(std::uintptr_t vehicle_object, std::uint32_t type) noexcept;
// Stride of the component pool for `type`: an upper bound on the component's size.
std::uint64_t component_stride(std::uint32_t type) noexcept;
// Where in the vehicle object its position is kept, within a cell of the map (32 m wide, so it jumps by that much), 0 if it was not found. Slow: for the test driver.
std::uint32_t find_position(std::uintptr_t vehicle_object, const natives::Vec3& forward) noexcept;

} // namespace entity
