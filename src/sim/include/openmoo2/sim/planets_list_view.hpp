// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the planets list screen shows (docs/re/planets-list.md): every planet the viewer could settle or study, with the
// facts of its row and the flags the five display restrictions test, plus the stars of the small star map. Plain
// records with the original's field meanings; the save layer fills them. Read-only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/sim/galaxy.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kPlanetsListCapacity = 360;  // the original's list holds one record per planet slot

inline constexpr std::int8_t kNoColonyOwner = -1;

// One listed planet (planet kind 3 at a star the viewer has explored, not the viewer's own colony, no outpost).
struct PlanetsListPlanet {
    std::uint16_t planet = 0;  // planet number
    std::uint16_t star = 0;
    std::string name{};                // star name and the planet's roman numeral, e.g. "Sol I"
    std::uint8_t climate = 0;          // planet type 0..9
    std::uint8_t size = 0;             // 0 tiny .. 4 huge
    std::uint8_t gravity = 0;          // 0 low, 1 normal, 2 heavy
    std::uint8_t richness = 0;         // mineral class 0 ultra poor .. 4 ultra rich
    std::uint8_t food = 0;             // planet byte +0x0B: food per farmer; 0 marks a hostile environment
    std::int16_t max_population = 0;   // the viewer's race's limit on this planet
    std::int16_t minerals = 0;         // industry per worker of the mineral class (the economy rule table)
    std::int16_t gravity_penalty = 0;  // percent of production lost on this planet (0, 25 or 50)
    std::uint8_t special = 0;  // planet special shown on the row (4..7 or 10 when the star's special matches), else 0
    // Another empire's colony on the planet (not an outpost): its owner and the name the row shows under the planet.
    std::int8_t colony_owner = kNoColonyOwner;
    std::uint8_t colony_colour = 0;  // colour number (player +0x26) of that owner
    std::string colony_label{};      // the owner's race text, or the monster guarding the star when nobody colonised it
    bool guarded = false;  // a monster in orbit at the star and no colony on the planet: colony_label is its name
    std::uint8_t guard_owner = 0;  // the monster's owner number (9 and up) when `guarded`
    // The facts the display restrictions test.
    bool enemy_present = false;  // an other empire has a colony or ships at the star
    bool in_range = false;       // within the extended ship range of the viewer's colonies (or an ally's)
};

// One star on the small star map: position in galaxy coordinates, the picture class of its marker and what the line
// under the map says about it while the pointer is on it.
struct PlanetsMapStar {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t marker = 8;       // an empire's colour (`colour_picture`), 8 = plain, 10 = black hole
    std::string name{};            // the star's name
    std::int8_t home_colour = -1;  // colour number of the empire whose home star it is, -1 none (frames its box)
    bool explored = false;         // the viewer has explored it (or sees everything)
    bool black_hole = false;
};

// A ship of the viewer that could be sent to a planet: a colony ship (kind 1) or an outpost ship (kind 4), with the
// trip planner's answer for every star (docs/re/planets-list.md "Sending ships").
struct PlanetsListShip {
    std::uint16_t slot = 0;  // the ship's slot in the ship table (a move command names it)
    std::uint8_t kind = 1;   // 1 colony ship, 4 outpost ship
    std::int16_t star = -1;  // the star it stands at, -1 between stars
    std::uint16_t x = 0;     // position in galaxy units (for the line on the star map)
    std::uint16_t y = 0;
    std::int16_t colonise_planet = -1;  // planet number of its colonise order, -1 none
    std::int16_t weight = 0;            // 0 in orbit, 1000 with a move order, 2000 on the way: picks the nearest
    bool free = false;                  // may be sent without cancelling an order (the SEND buttons' test)
    bool passed_over = false;           // has a course and is left out when the list looks for a planet's nearest ship
    std::string name{};
    std::vector<std::uint8_t> eta{};      // per star: turns of the trip, 255 = the planner refuses
    std::vector<std::uint8_t> blocked{};  // per star: the refusal is a black hole on the lane
};

// The data of the planets list.
struct PlanetsListView {
    PlayerId viewer = 0;
    std::uint8_t viewer_colour = 0;            // colour number of the viewer's empire (picks the ship icons)
    std::vector<PlanetsListPlanet> planets{};  // in planet-table order
    std::vector<PlanetsMapStar> stars{};
    std::int32_t map_scale = 15;  // the galaxy's map scale (the original's maximum scale variable)
    bool colony_ship = false;     // the viewer has a colony ship that could be sent: the SEND COLONY SHIP button is lit
    bool outpost_ship = false;    // the same for outpost ships
    // The viewer's colony and outpost ships in the order of the original's ship stacks: place after place, at each
    // place the colony ships before the outpost ships (docs/re/planets-list.md "Sending ships").
    std::vector<PlanetsListShip> ships{};
    // The hyperspace flux runs: the SEND buttons are dark and nothing is offered, in the original also to a race whose
    // ships fly through it (#1003).
    bool hyperspace_flux = false;
    bool flies_through_flux = false;  // such a race (its ships have trip times then, others have none)
};

// The Remake's way: a race whose ships fly through the hyperspace flux is offered them all the time.
void offer_fast_ships(PlanetsListView& view) noexcept;

// The ship the SEND button of `kind` (1 colony, 4 outpost) would send to the planets of `star`: the smallest trip time
// plus the ship's weight (free ships first, then ships with a move order, then ships on the way); the first of equal
// ones. -1 when no ship can go there.
// With `planet` >= 0 a ship that already has the colonise order for that planet wins an equal cost.
[[nodiscard]] std::int32_t nearest_ship(const PlanetsListView& view, std::uint8_t kind, std::size_t star,
                                        std::int32_t planet = -1) noexcept;
// The name of the monster that guards `planet`'s star (the question before a SEND), empty when the row names no guard.
[[nodiscard]] std::string_view planet_guard(const PlanetsListView& view, std::uint16_t star,
                                            std::uint16_t planet) noexcept;
// True when at least one ship of `kind` can reach `star` (the original's "twinkling" flag of the star).
[[nodiscard]] bool star_reachable(const PlanetsListView& view, std::uint8_t kind, std::size_t star) noexcept;
// True when no ship could reach `star` and some trip failed because of a black hole on the lane.
[[nodiscard]] bool star_blocked_by_black_hole(const PlanetsListView& view, std::uint8_t kind,
                                              std::size_t star) noexcept;

// The sort buttons and the five display restrictions of the screen.
enum class PlanetsSort : std::uint8_t { climate, minerals, size };
inline constexpr std::size_t kPlanetsSortCount = 3;

// The switches of the list's filters.
struct PlanetsFilters {
    bool no_enemy = false;        // drop planets at stars where another empire has colonies or ships
    bool normal_gravity = false;  // drop planets with a gravity penalty for the viewer
    bool non_hostile = false;     // drop planets with 0 food
    bool mineral_rich = false;    // drop ultra poor and poor planets
    bool in_range = true;         // drop planets out of the viewer's extended range (on at the start)
};

// The list the screen shows, as indices into `PlanetsListView::planets`.
struct PlanetsListOrder {
    std::vector<std::size_t> order{};
    // Rebuilds the list for new filters the way the original does: only when the number of matching planets differs
    // from the current list's is the list replaced (in planet order) and sorted again; the same count keeps the old
    // list. `sort` is the sort button in force. Returns whether the list was replaced.
    bool refilter(const PlanetsListView& view, const PlanetsFilters& filters, PlanetsSort sort);
    // Sorts the list as it is (descending by the sort key, not stable: the original's qsort).
    void resort(const PlanetsListView& view, PlanetsSort sort);
};

// Whether a planet passes the restrictions.
[[nodiscard]] bool planet_passes(const PlanetsListPlanet& planet, const PlanetsFilters& filters) noexcept;

}  // namespace openmoo2::sim
