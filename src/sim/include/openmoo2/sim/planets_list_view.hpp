#pragma once
// What the planets list screen shows (docs/re/planets-list.md): every planet the viewer could settle or study, with the
// facts of its row and the flags the five display restrictions test, plus the stars of the small star map. Plain
// records with the original's field meanings; the save layer fills them. Read-only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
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
    // The facts the display restrictions test.
    bool enemy_present = false;  // an other empire has a colony or ships at the star
    bool in_range = false;       // within the extended ship range of the viewer's colonies (or an ally's)
};

// One star on the small star map: position in galaxy coordinates, the picture class of its marker and what the line
// under the map says about it while the pointer is on it.
struct PlanetsMapStar {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t marker = 8;       // 0..7 = empire colour (a home star), 8 = plain, 10 = black hole
    std::string name{};            // the star's name
    std::int8_t home_colour = -1;  // colour number of the empire whose home star it is, -1 none (frames its box)
    bool explored = false;         // the viewer has explored it (or sees everything)
    bool black_hole = false;
};

struct PlanetsListView {
    PlayerId viewer = 0;
    std::vector<PlanetsListPlanet> planets{};  // in planet-table order
    std::vector<PlanetsMapStar> stars{};
    std::int32_t map_scale = 15;  // the galaxy's map scale (the original's maximum scale variable)
    bool colony_ship = false;     // the viewer has a colony ship that could be sent: the SEND COLONY SHIP button is lit
    bool outpost_ship = false;    // the same for outpost ships
};

// The sort buttons and the five display restrictions of the screen.
enum class PlanetsSort : std::uint8_t { climate, minerals, size };
inline constexpr std::size_t kPlanetsSortCount = 3;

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
