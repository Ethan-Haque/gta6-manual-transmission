#pragma once

// Vehicles without gears to shift: the mod leaves them to the game altogether. Pure logic, unit tested.
namespace trans {

// The numbers of GET_VEHICLE_CLASS, see hud/look.hpp. The plane's was seen in the game, the others are GTA V's.
constexpr int kBoatClass = 14, kHelicopterClass = 15, kPlaneClass = 16;

// `vehicle_class` is negative while unknown: then it passes for a car.
constexpr bool left_to_game(int vehicle_class) {
    return vehicle_class == kBoatClass || vehicle_class == kHelicopterClass || vehicle_class == kPlaneClass;
}

} // namespace trans
