#pragma once

#include <cstdint>

// What kind of car the player drives, and what its engine, clutch and gearbox are like. Pure logic, unit tested.
//
// The game tells torque, revs and gears of a car. Two with the same numbers can still be nothing alike: an old coupe that lives from its
// revs, and a hatchback that only gets you to work. So the known models have a kind each (car_catalog.hpp), and the numbers decide for the rest.
namespace trans {

enum class Kind { Superbike, DirtBike, Cruiser, Supercar, Sports, LightClassic, Sixties, ModernMuscle, OldMuscle, Economy, OldSedan, Luxury,
    OldPickup, Truck, Electric };
constexpr int kKinds = 15;

// With the settings as they come: 0.5 s up, 0.9 s down, 0.3 kg m2. car_feel() turns it into factors on whatever the player has set.
struct Character {
    const char* name;
    float rise, fall;        // seconds from idle to the limiter at full gas, and back
    float inertia;           // engine and flywheel, kg m2
    float torque, max_rpm;   // of an ordinary engine of this kind: a bigger one is a little lazier
    // Factors on the settings.
    float grab;              // time the clutch takes to pull engine and wheels together
    float drag;              // time the revs take to be dragged up after a downshift without a blip
    float kick;              // and how hard that holds the car back
    // The lever.
    float lever;             // seconds from one gear to the next
    float thunk, click;      // what the controller tells of a gear that goes in: weight, and how crisp it is
    // The engine, in the controller.
    float shake;             // at idle
    float lope;              // how uneven that is, 0..1
    float buzz;              // near the limiter
    int gears;               // forward gears of the real one, 0: as many as in the game
};

const Character& character(Kind kind);

// What the game tells about a car. Negative or 0 while unknown.
struct CarFacts {
    std::uint64_t model{};
    int vehicle_class{-1}; // GET_VEHICLE_CLASS
    float max_rpm{}, peak_torque{};
    int gears{};           // forward gears in the game's box
    bool no_reverse{};
};

struct CarCharacter {
    Kind kind{Kind::Economy};
    int gears{};  // 0: the game's own box
    bool known{}; // the model is in the catalogue
    float redline{}; // rpm, 0 when it is not known
};

CarCharacter character_of(const CarFacts& facts);

} // namespace trans
