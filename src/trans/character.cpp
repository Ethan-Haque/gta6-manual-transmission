#include "trans/character.hpp"

#include "trans/car_catalog.hpp"

#include <array>

namespace trans {
namespace {

// The numbers of GET_VEHICLE_CLASS, see hud/look.hpp.
enum VehicleClass { kCompact, kSedan, kSuv, kCoupe, kMuscle, kSportsClassic, kSports, kSuper, kMotorcycle, kOffroad, kIndustrial, kUtility, kVan,
    kCommercial = 20 };

constexpr float kDieselRpm = 4000.0f; // trucks, tractors and diesel vans turn no faster; the slowest ordinary engine reaches 4400

constexpr std::array<Character, kKinds> kCharacters{{
    // The levers are far quicker than real ones: a clutch button is let go 0.14 s after the shift, often after 0.04 s (468 recorded shifts),
    // and with real times a third of the shifts ground. The controller's part is meant to be noticed only when looked for.
    //                     rise   fall  inertia torque rpm grab   drag   kick   lever   thunk   click   shake   lope   buzz  gears
    {"superbike",           0.18f, 0.35f, 0.08f, 60.0f, 13000, 0.70f, 0.50f, 1.10f, 0.020f, 0.035f, 0.122f, 0.000f, 0.00f, 0.090f, 0},
    {"dirt bike",           0.20f, 0.35f, 0.07f, 40.0f, 9000, 0.75f, 0.55f, 1.25f, 0.025f, 0.035f, 0.105f, 0.030f, 0.30f, 0.060f, 0},
    {"cruiser",             0.40f, 0.70f, 0.20f, 110.0f, 6000, 1.00f, 1.10f, 1.30f, 0.050f, 0.122f, 0.105f, 0.055f, 0.60f, 0.015f, 0},
    {"supercar",            0.22f, 0.45f, 0.16f, 480.0f, 8500, 0.60f, 0.60f, 1.00f, 0.025f, 0.035f, 0.140f, 0.010f, 0.00f, 0.066f, 6},
    {"sports car",          0.35f, 0.70f, 0.26f, 420.0f, 7000, 0.85f, 0.85f, 0.95f, 0.030f, 0.052f, 0.105f, 0.007f, 0.00f, 0.030f, 6},
    {"light classic",       0.30f, 0.55f, 0.19f, 160.0f, 7100, 0.80f, 0.70f, 0.85f, 0.035f, 0.052f, 0.140f, 0.013f, 0.10f, 0.054f, 5},
    {"sixties sports car",  0.40f, 0.65f, 0.32f, 400.0f, 6000, 0.90f, 1.00f, 1.05f, 0.050f, 0.087f, 0.140f, 0.025f, 0.35f, 0.036f, 4},
    {"modern muscle",       0.45f, 0.90f, 0.42f, 560.0f, 6500, 0.90f, 1.15f, 1.10f, 0.050f, 0.098f, 0.087f, 0.030f, 0.40f, 0.024f, 6},
    {"old muscle",          0.55f, 0.90f, 0.50f, 457.0f, 5250, 1.00f, 1.30f, 1.30f, 0.070f, 0.122f, 0.087f, 0.050f, 0.60f, 0.030f, 4},
    {"economy car",         0.45f, 0.90f, 0.26f, 200.0f, 6300, 1.30f, 1.00f, 0.80f, 0.045f, 0.042f, 0.042f, 0.000f, 0.00f, 0.000f, 5},
    {"old sedan",           0.65f, 1.00f, 0.40f, 268.0f, 4800, 1.35f, 1.25f, 0.85f, 0.080f, 0.070f, 0.028f, 0.013f, 0.20f, 0.000f, 4},
    {"heavy modern car",    0.55f, 1.10f, 0.42f, 550.0f, 6400, 1.30f, 1.15f, 0.85f, 0.055f, 0.070f, 0.035f, 0.000f, 0.00f, 0.000f, 6},
    {"old pickup",          0.65f, 1.00f, 0.48f, 330.0f, 4800, 1.20f, 1.35f, 1.20f, 0.100f, 0.126f, 0.070f, 0.030f, 0.20f, 0.015f, 4},
    {"truck",               0.75f, 1.90f, 4.00f, 1850.0f, 2200, 1.00f, 1.00f, 1.00f, 0.120f, 0.140f, 0.070f, 0.050f, 0.10f, 0.000f, 0},
    {"one gear",            0.50f, 0.90f, 0.30f, 0.0f, 0, 1.00f, 1.00f, 1.00f, 0.000f, 0.000f, 0.000f, 0.000f, 0.00f, 0.000f, 0},
}};

Kind by_numbers(const CarFacts& f) {
    const bool old_box = f.gears > 0 && f.gears <= 4; // automatics had three or four gears in the eighties and five from the nineties on
    if (f.vehicle_class == kMotorcycle || f.no_reverse)
        return f.max_rpm > 0.0f && f.max_rpm < 7500.0f ? Kind::Cruiser : f.peak_torque > 0.0f && f.peak_torque < 40.0f && f.max_rpm < 11000.0f
            ? Kind::DirtBike : Kind::Superbike;
    switch (f.vehicle_class) {
    case kIndustrial: case kUtility: case kCommercial: return Kind::Truck;
    case kCompact: return Kind::Economy;
    case kSuv: return old_box ? Kind::OldPickup : Kind::Luxury;
    case kOffroad: return f.gears > 5 ? Kind::Luxury : Kind::OldPickup;
    case kMuscle: return old_box ? Kind::OldMuscle : Kind::ModernMuscle;
    case kSportsClassic: return old_box ? Kind::Sixties : Kind::LightClassic;
    case kSports: return f.gears > 0 && f.gears <= 5 ? Kind::LightClassic : Kind::Sports;
    case kSuper: return Kind::Supercar;
    case kVan: return old_box ? Kind::OldPickup : Kind::Economy;
    default: break;
    }
    if (old_box) return Kind::OldSedan;
    if (f.max_rpm >= 8000.0f) return Kind::Supercar;
    return f.gears > 5 && f.peak_torque > 400.0f ? Kind::Luxury : Kind::Economy;
}

} // namespace

const Character& character(Kind kind) { return kCharacters[static_cast<std::size_t>(kind)]; }

CarCharacter character_of(const CarFacts& facts) {
    if (facts.gears == 1) return {Kind::Electric, 0, false};
    const auto* entry = find_car(facts.model);
    const Kind kind = facts.max_rpm > 0.0f && facts.max_rpm < kDieselRpm ? Kind::Truck : entry ? entry->kind : by_numbers(facts);
    // A diesel in a pickup keeps the pickup's box only if it has one of its own.
    const int gears = entry && entry->gears > 0 && kind == entry->kind ? entry->gears : character(kind).gears;
    return {kind, gears, entry != nullptr, entry ? static_cast<float>(entry->redline) : 0.0f};
}

} // namespace trans
