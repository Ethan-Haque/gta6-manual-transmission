#pragma once

// Whether the player drives the car, or somebody else does: a taxi's driver, a partner. Pure logic, unit tested.
namespace trans {

// `occupant` sits in the driver's seat now, `nobody` if it is empty. `own_seat` is the one the player uses: -1 the driver's,
// from 0 on the others, less when unknown.
// Climbing in or out the player is in no seat yet, or no more, and the car is theirs all the same: it would roll off.
template<typename Id>
[[nodiscard]] bool at_wheel(const Id& occupant, const Id& player, const Id& nobody, int own_seat) {
    if (occupant == nobody) return own_seat < 0;
    return occupant == player;
}

} // namespace trans
