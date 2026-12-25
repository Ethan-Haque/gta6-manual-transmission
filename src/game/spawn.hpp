#pragma once

#include "core/memory.hpp"
#include "game/natives.hpp"

#include <cstdint>

// Puts a vehicle in the world through the game's own create queue. For the test driver only.
// The request and the pattern come from VISE's vehicle_create (MIT) for Scarlett 1.0.2.1: see THIRD_PARTY_NOTICES.md.
namespace spawn {

enum class Answer { Taken, Busy, Refused, Unavailable };

// `model` has to be loaded. The vehicle is there within a second or so; the game gives no handle for it.
// Call only from the tick (game thread).
Answer vehicle(const memory::Image& image, std::uint64_t model, const natives::Vec3& position, float heading);

} // namespace spawn
