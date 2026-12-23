// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's trip planner for one ship and a destination star (docs/re/fleet-movement.md "The trip planner"),
// as far as the planets list needs it: arrival time in turns, whether the trip is possible and why not. Reads the save
// only.
//
// Not modelled (so the arrival time can differ from the original's): the navigation bonus of an officer on the ship,
// slow-down inside nebulae and in a rival's flagged zone (the nebula pictures are not in a save), the black-hole
// segment test for a ship between stars, the hyperspace-flux event's refusal, jump bases.
#include <cstddef>
#include <cstdint>

#include "openmoo2/save/game_state.hpp"  // kShipSpecialsOffset: design specials bit field (bit 11: extended fuel)
#include "openmoo2/save/save.hpp"

namespace openmoo2::save {

inline constexpr std::uint8_t kNoEta = 0xFF;

// Turns to a star and why the ship may not go.
struct TripPlan {
    bool ok = false;            // the ship can go there
    std::uint8_t eta = kNoEta;  // turns; kNoEta when not ok
    bool blocked = false;       // the lane passes a black hole and nothing overrides that
    bool out_of_range = false;  // the star is outside the empire's (and its allies') supply range
    bool no_drive = false;
};

// Offsets inside the records the planner reads.
inline constexpr std::size_t kPlayerSpeedOffset = 0x5A0;  // parsecs per turn of the empire's best drive

// `ship` is a slot of `save.ships`, `dest` a star number below `save.star_count`.
[[nodiscard]] TripPlan plan_trip(const SaveFile& save, std::size_t ship, std::size_t dest);

// The black hole mark of the lane from star `from` to star `to`: the star record's bit for the original's 72 slots; a
// larger Remake galaxy's stars from 72 on have no bit, their lane is tested with the generator's geometry (#163).
[[nodiscard]] bool star_lane_blocked(const SaveFile& save, std::size_t from, std::size_t to);

}  // namespace openmoo2::save
