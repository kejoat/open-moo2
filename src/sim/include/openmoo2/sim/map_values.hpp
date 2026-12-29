// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The numbers of one empire that the right panel of the galaxy map shows over its five pictures
// (docs/re/galaxy-map.md "Panel values", #240). Plain values; the save layer fills them (save/map_values.hpp).
#include <cstdint>

namespace openmoo2::sim {

// Numbers the map screens show.
struct MapValues {
    std::int32_t treasury = 0;
    std::int16_t income = 0;     // net BC per turn
    std::uint8_t tax_rate = 0;   // percent
    bool show_tax_rate = false;  // the original does not print it; the Remake's setting does (#701)
    std::int16_t command_points = 0;
    std::int16_t command_used = 0;
    std::int16_t food = 0;  // balance of the colonies that are not blockaded
    std::int16_t freighters = 0;
    std::int16_t freighters_free = 0;      // below 0 when the colonies need more than there are
    std::int32_t freighters_to_scrap = 0;  // sim::freighters_to_scrap: a click offers so many
    std::int16_t research = 0;             // points per turn
    bool research_pending = false;         // a field was completed and the next one is not chosen yet
    bool has_target = false;
    std::int16_t research_turns = -1;  // estimate for the target: 0 = it is known already, -1 = never
    std::int32_t research_chance = 0;  // percent of completing it at this turn's end

    friend bool operator==(const MapValues&, const MapValues&) = default;
};

}  // namespace openmoo2::sim
