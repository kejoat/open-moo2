// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What one player knows about the galaxy (ADR 0005: the UI and every non-classic AI read the game through a player
// view, never the raw state). Every star and nebula is visible to everyone, as on the original's galaxy map
// (unexplored stars are drawn too; verified 2026-12-13). Star names and fleets follow the rules that decide who has
// seen what (docs/re/galaxy-map.md).
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/map_values.hpp"

namespace openmoo2::sim {

// How the galaxy map labels a star (docs/re/galaxy-map.md "Star names"): not at all, in the plain colour (explored),
// or in the colour of the empire that owns a colony there and is known to the viewer.
enum class NameTone : std::uint8_t { hidden, plain, owner };

// One empire's part of a star name: its colour number and how many colonies it has at the star.
struct StarShare {
    std::uint8_t colour = 0;
    std::uint8_t colonies = 0;
};

// One star as the viewer sees it.
struct StarSight {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t size = 0;
    StarClass spectral = StarClass::blue;
    std::string name{};
    NameTone name_tone = NameTone::hidden;
    std::uint8_t owner_colour = 0;  // empire colour number 0..12 for NameTone::owner
    bool explored = false;          // the viewer has visited the star (the fleet panel's readouts)
    // The star at the other end of a wormhole whose line the map draws from this star (docs/re/galaxy-map.md
    // "Wormhole lines"): the viewer has explored this star or sees everything. kNoStar = no line.
    std::uint16_t wormhole_to = 0xFFFF;
    // The star the viewer's new ships of this star are sent to (docs/re/galaxy-map.md "Relocation lines"). kNoStar =
    // they stay.
    std::uint16_t relocation_to = 0xFFFF;
    // The rest: docs/re/galaxy-map.md "Star names" and "Marks at a star".
    bool foreign_unexplored = false;         // only an all-seeing viewer sees this name: it stands in brackets
    bool outposts_only = false;              // small letters, a darker colour
    std::vector<StarShare> shares{};         // empires the viewer knows with a colony there, when there are several
    std::uint8_t promised_to_colour = 0xFF;  // the viewer has promised the star to the empire of this colour
    bool gate_first = false;                 // the viewer has the first kind of gate there (picture 33)
    bool gate_second = false;                // the second kind (picture 21)
};

// Where a fleet's icon goes (docs/re/galaxy-map.md "Fleets"). The numbers are the original's icon-slot numbers.
enum class FleetSpot : std::uint8_t {
    star_primary = 0,  // top right of a star: the viewer's own fleet, else the first fleet seen there
    star_ordered = 1,  // top left of a star: a fleet that has been ordered to move
    star_second = 2,   // left column below the ordered slot: the second foreign fleet at a star
    star_third = 3,    // the next one down (also used by every further fleet: they overlap)
    in_transit = 5,    // on its position between two stars
};

inline constexpr std::uint16_t kNoStar = 0xFFFF;

// One fleet icon: a group of ships of one empire with the same position and state, that the viewer sees.
struct FleetSight {
    std::uint8_t owner = 0;
    // Icon picture: the empire's colour (`colour_picture`: 0..7, 16..20), else 8 for the invaders and 9..14 for the
    // guardian and the monsters.
    std::uint8_t picture = 0;
    FleetSpot spot = FleetSpot::star_primary;
    std::uint16_t star = kNoStar;  // star table index for the star spots
    std::uint16_t x = 0;           // galaxy position of the ships (used for in_transit)
    std::uint16_t y = 0;
    std::uint16_t ships = 0;  // ships of the fleet that are seen
    // All ships of the owner at the head ship's position (the star system popup's tooltip, the line of the fleets
    // screen); with ViewOptions::count_seen_ships those the viewer sees.
    FleetCounts counts{};
    std::string head_name{};  // name of the fleet's first ship (the tooltip of a monster fleet)
    // Movement line (docs/re/galaxy-map.md "Movement lines"): the star it runs to, kNoStar when the viewer sees none.
    std::uint16_t line_to = kNoStar;
    std::int16_t eta = -1;  // turns left shown as the "eta" text next to the line; -1 = no text (fleet not in transit)
    // The same for the fleet's own course whether or not the viewer sees its line: the map draws it while the fleet is
    // the selected one (its panel is open), docs/re/galaxy-map.md "Movement lines".
    std::uint16_t route_to = kNoStar;
    std::int16_t route_eta = -1;
    // Only for the viewer's own fleets: the turns of a trip that is ordered but has not begun (-1 = none), and how far
    // the ship with the shortest range can go from a colony, in parsecs.
    std::int16_t order_eta = -1;
    // A fleet of another person on its way that this one can still send elsewhere: neither its goal nor its turns are
    // known (ViewOptions::orders_of_others_hidden, #1265).
    bool goal_hidden = false;
    std::uint16_t range = 0;
    bool selected = false;  // set by the map screen while the fleet's panel is open
    // The ships of the fleet that the viewer sees, as indexes into `GameState::ships` (table order): the fleets screen
    // lists them (docs/re/fleets-screen.md).
    std::vector<std::uint16_t> members{};
};

// The galaxy map of one empire.
struct GalaxyView {
    PlayerId viewer = 0;
    EmpireLayout layout{};  // the meaning of the owner codes in this view
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::uint32_t stardate_x10 = 0;  // the stardate x 10 the right panel shows (35000 = 3500.0)
    int date_shift = 0;              // what the panel adds to it (ViewOptions)
    bool hyperspace_flux = false;    // the map says so in its upper right corner
    std::vector<StarSight> stars{};  // in star-table order (the original draws them in this order)
    std::vector<Nebula> nebulae{};   // in table order
    // Fleet icons in the original's list order; it draws them from the last to the first, so the first is on top.
    std::vector<FleetSight> fleets{};
    std::optional<MapValues> values{};  // the right panel's numbers (save::to_map_values); empty = not drawn
};

// The original's order of the icon list: sorted by slot number, highest first, with its own unstable sort (shell sort
// below 16 icons, quicksort above); the icon on top of overlapping slots depends on it (docs/re/galaxy-map.md).
void sort_icons(std::vector<FleetSight>& fleets);

// Fills `view.fleets` with the fleets of `galaxy` that orbit the system's star (the slots 0, 2 and 3 of the icon list:
// ordered and moving fleets are not counted), in list order (docs/re/star-system-popup.md "Fleet strip").
void fill_system_fleets(StarSystemView& view, const GalaxyView& galaxy);

// Behind the windows of a turn the original's map still shows what it noted near the end of the turn's calculation: who
// owns the stars and which fleets are in sight (docs/re/galaxy-map.md "Behind the windows of a turn").
struct HeldMap {
    std::vector<std::uint8_t> owners{};  // per star the empire whose colour the name has, 0xFF = none (star +0x14)
    // Slots of the ships of others that were in sight, in ascending order; nullopt = not noted: who is in sight now.
    std::optional<std::vector<std::uint16_t>> ships{};
};

// Rule options of the galaxy view (off = the 1.31 view). `cloaked_ships_stay_hidden` =
// opt.view.cloaked_ships_stay_hidden: a ship whose stealth, cloaking or phasing special works gets its stealth value of
// 500. 1.31 counts only a damaged one, so a working device hides nothing and a broken one does.
struct ViewOptions {
    bool cloaked_ships_stay_hidden = false;
    // Repairs of what screens tell (docs/re/original-bugs.md 2.7); off = the original.
    bool count_seen_ships = false;       // fix.ui.hidden_ship_counts: a fleet's counts hold only ships the viewer sees
    bool name_unseen_guards = false;     // fix.ui.unseen_guard: who knows the galaxy is told of every monster at a star
    bool owners_at_brown_stars = false;  // fix.ui.star_and_planet_icons: brown stars of the small maps, too
    bool planet_numbers = false;         // fix.ui.planet_numbers: food, upkeep and gravity as the economy counts them
    bool whole_net = false;              // fix.popup.colony_numbers: ColonyView::whole_net
    // No option: what the rules of the game say, for ColonyView::replicator_industry.
    std::int32_t replicator_industry = 0;
    // fix.colony.bought_item_locked: production left over from a bought item that is gone counts for the first item of
    // the build list instead of showing it as bought (#1180).
    bool left_over_production = false;
    // fix.ui.build_time: a colony at a production blackout gets nowhere, also with a bought item (#2204).
    bool blackout_stops_turns = false;
    // Remake, no option: turn counts of 10000 and more are told, and a stalled colony sorts after them (#2205).
    bool long_turns = false;
    // Remake, no option: a ship of somebody else that has orders and leaves with the turn still stands in orbit. Only
    // with several humans at one computer there are such ships while somebody looks (#1185). One between two stars that
    // still takes orders shows no goal (#1265), and one that was scrapped or unloaded is still there (#1617).
    bool orders_of_others_hidden = false;
    // Remake, no option: nothing tells of colonies, outposts and technologies of empires the viewer has not met: not
    // the letters of a star's name (#1614), the line of a fleet (#1615), nor the damage bar of a ship (#1616). The
    // original tells them.
    bool unmet_hidden = false;
    // Remake, no option: the planets list and its questions name a monster only when its own owner is in sight (#1911).
    // Classic keeps naming the first of the ship table as soon as any monster is seen at the star; which one the
    // original names has not been looked at.
    bool guard_in_sight_only = false;
    int date_shift = 0;  // Remake: a map of a campaign shows another date than the rules count (#2101)
    // Classic, while windows of a turn wait: owners and foreign fleets as they were noted (#1780); null = as they are.
    std::shared_ptr<const HeldMap> held{};
};
[[nodiscard]] ViewOptions view_options_from(const std::vector<std::string>& enabled);

// The view built from the state.
[[nodiscard]] GalaxyView galaxy_view(const GameState& state, PlayerId viewer, const ViewOptions& options);

// The fleet of `owner` in orbit at a star (number into the view's fleet list): the one of the star box's ship strip.
[[nodiscard]] std::optional<std::size_t> fleet_at_star(const GalaxyView& view, std::size_t star,
                                                       std::uint8_t owner) noexcept;
// The fleet (a number into `view.fleets`) that holds the ship `ship` (index into `GameState::ships`); nullopt when the
// viewer sees no such fleet. Fleet numbers change whenever the view is built again, ship numbers do not.
[[nodiscard]] std::optional<std::size_t> fleet_of_ship(const GalaxyView& view, std::uint16_t ship) noexcept;

}  // namespace openmoo2::sim
