#pragma once

#include "trans/character.hpp"

#include <cstddef>
#include <cstdint>

// The kinds of the cars in the game, by the real ones they are modelled on. Pure data, unit tested.
namespace trans {

struct CarEntry {
    std::uint64_t model; // GET_ENTITY_MODEL
    Kind kind;
    int gears; // where the real one has another number than is usual for its kind, otherwise 0
    int redline{}; // rpm where the red of the dial in its cabin begins, can be more than its engine reaches; 0: not known
};

const CarEntry* find_car(std::uint64_t model); // null when it is not known
const CarEntry* cars(std::size_t& count);      // sorted by model

} // namespace trans
