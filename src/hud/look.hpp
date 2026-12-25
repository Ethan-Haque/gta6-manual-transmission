#pragma once

#include "config.hpp"

// Which look the gauge gets by itself. Pure logic, unit tested.
namespace gauge {

// The numbers of GET_VEHICLE_CLASS are those of GTA V. Seen in the game: 1, 2, 3, 6, 8, 10, 11, 12 and 20, on vehicles that
// fit. 29 is new and holds many ordinary ones.
enum VehicleClass { kCompact, kSedan, kSuv, kCoupe, kMuscle, kSportsClassic, kSports, kSuper, kMotorcycle, kOffroad, kIndustrial,
    kUtility, kVan, kCommercial = 20 };

// Trucks, tractors and diesel vans reach 2200 to 3200 rpm, and the slowest ordinary engine 4400.
constexpr float kDieselRpm = 4000.0f, kSuperRpm = 8000.0f;

// The game's cars run from old box sedans to new ones, and nothing known tells their year. Their gearbox gives a good idea:
// automatics had three or four gears in the eighties and five from the nineties on; today it is six to ten.
inline GaugeLook by_age(int forward_gears, GaugeLook recent) {
    return forward_gears <= 0 || forward_gears > 5 ? recent : forward_gears == 5 ? GaugeLook::Nineties : GaugeLook::Eighties;
}

// `max_rpm` and the class are negative while unknown, `forward_gears` is 0.
inline GaugeLook auto_look(int vehicle_class, float max_rpm, bool no_reverse, int forward_gears = 0) {
    const bool engine = max_rpm > 0.0f;
    if (vehicle_class == kMotorcycle || (engine && no_reverse)) return GaugeLook::Bike; // nothing else lacks a reverse gear
    if (engine && max_rpm < kDieselRpm) return GaugeLook::Truck;
    switch (vehicle_class) {
    case kIndustrial: case kUtility: case kCommercial: return GaugeLook::Truck;
    case kSuv: case kOffroad: return GaugeLook::Offroad;
    case kMuscle: return GaugeLook::Muscle;
    case kSportsClassic: return GaugeLook::Classic;
    case kSuper: return GaugeLook::Sport;
    case kSports: return by_age(forward_gears, GaugeLook::Sport);
    default: return by_age(forward_gears, max_rpm >= kSuperRpm ? GaugeLook::Sport : GaugeLook::Modern);
    }
}

} // namespace gauge
