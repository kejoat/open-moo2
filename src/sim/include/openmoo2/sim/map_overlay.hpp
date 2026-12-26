// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The data behind the galaxy map's quality-of-life overlays (#170, docs/design/overlays.md). Everything is derived from
// what the viewer's own colonies and fleets know; nothing here changes the game and nothing is stored.
#include <cstdint>
#include <vector>

#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/star_colonies.hpp"

namespace openmoo2::sim {

inline constexpr std::int32_t kUnitsPerParsec = 30;  // galaxy units in one parsec

// What the viewer's own colonies make of one star (same order as `GalaxyView::stars`).
struct StarOverlay {
    std::uint8_t own_colonies = 0;  // colonies of the viewer that are no outposts
    std::uint8_t own_outposts = 0;
    std::uint16_t scan_units = 0;  // scanner range of the star's best colony in galaxy units, 0 = no own colony
};

// An own fleet on its way: the turns until the first of the fleets heading for `star` arrives, and how many ships
// of the viewer travel there.
struct Arrival {
    std::uint16_t star = kNoStar;
    std::int16_t turns = 0;
    std::uint16_t ships = 0;
};

// The extra information drawn over the galaxy map.
struct MapOverlayView {
    std::uint8_t viewer_colour = 0xFF;  // empire colour number 0..7 of the viewer (text colour); 0xFF = unknown
    std::vector<StarOverlay> stars{};
    std::vector<Arrival> arrivals{};  // one per destination star, ordered by star index
    // Growth and production per star (star_colonies, from the colonies list); empty = not worked out.
    std::vector<StarColonies> colonies{};
    std::vector<std::uint16_t> supply{};  // stars with a colony or an outpost of the viewer or of an ally
    std::uint16_t ship_range = 0;         // how far the viewer's ships can go from one of them, in parsecs
};

inline constexpr std::uint16_t kUnlimitedRange = 255;  // parsecs: farther than any galaxy

// Scanner range of an empire in parsecs without buildings (the visibility rule of the player view).
[[nodiscard]] int scan_range_parsecs(const Empire& empire) noexcept;

// How far a ship of the empire can go from a colony, in parsecs: half as much again with the range special (the rule
// of the trip planner, Movement::ship_range).
[[nodiscard]] std::uint16_t ship_range_parsecs(const Empire& empire, const Ship& ship) noexcept;

// Arrivals of the viewer's fleets that are in transit (`FleetSight::eta` >= 0), grouped by destination star.
[[nodiscard]] std::vector<Arrival> own_arrivals(const GalaxyView& view);

// A star that belongs to an empire on the viewer's map.
struct HeldStar {
    std::uint16_t star = kNoStar;
    std::uint8_t colour = 0;  // empire colour number
};

// The stars the areas of the map are made of (#698): those whose name the map writes in an empire's colour. It gets the
// finished view and not the state, so it cannot know more than the player sees.
[[nodiscard]] std::vector<HeldStar> held_stars(const GalaxyView& view);

// Two stars of one empire that the areas' style "corridors" joins with a band.
struct StarLink {
    std::uint16_t from = kNoStar;
    std::uint16_t to = kNoStar;
    std::uint8_t colour = 0;
};
inline constexpr std::int32_t kLinkParsecs = 8;  // the longest band but for a wormhole's

// The bands between held stars: neighbours are two stars of an empire none of whose other stars is nearer to both. A
// band that would touch another empire's star is left out, and of two that cross the longer one. Before these come the
// bands along the wormholes the map shows between two stars of one empire; they may lie under others.
[[nodiscard]] std::vector<StarLink> star_links(const GalaxyView& view, const std::vector<HeldStar>& held);

// Builds it from a state; changes nothing.
[[nodiscard]] MapOverlayView map_overlay_view(const GameState& state, const GalaxyView& view);

}  // namespace openmoo2::sim
