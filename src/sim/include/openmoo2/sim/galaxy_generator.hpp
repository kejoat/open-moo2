// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The galaxy generator of 1.31 (docs/re/galaxy-generator.md): builds the star and planet tables of a new game from the
// galaxy seed, with the same random draws in the same order as the original (ADR 0005). Pure integer code; rule values
// come in as GalaxyRules (data/rules), what the original reads from the player's data files (star names, label font,
// nebula pictures) as GalaxyInputs, filled by the content layer. Nothing of the player's data is stored in the repo.
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

// What the generator reads from the player's own data files.
struct GalaxyInputs {
    struct LabelFont {
        std::array<std::uint8_t, 256> advance{};  // advance width per character code
        std::int16_t spacing = 0;                 // horizontal spacing added to every character
    };
    std::vector<std::string> star_names{};  // name list in file order (the generator shuffles it)
    std::array<LabelFont, 6> fonts{};       // map label fonts
    std::uint16_t nebula_width = 0;         // size of the first nebula picture
    std::uint16_t nebula_height = 0;
    std::array<std::vector<std::uint8_t>, kNebulaKinds> nebula_masks{};  // raw smallest picture of each nebula kind
};

// Home world traits of one player (player record fields that the generator reads).
struct RaceTraits {
    bool light_gravity = false;
    bool heavy_gravity = false;
    bool water_dweller = false;
    bool large_home = false;
    std::int8_t minerals = 0;  // -1 poor, 0 abundant, 1 rich
    bool artifacts = false;
    bool no_food = false;  // rock_eater: needs no food world
    // what the advanced start's colony step reads to value a planet for the empire (player record fields)
    std::uint8_t growth = 0;  // +0x8A0: 0, 50, 100 or 206 (-50)
    bool underground = false;
    bool poor_food = false;
    bool pollution_proof = false;
    bool tech_pop5 = false;  // the empire knows the population technology (state 3)
    bool tech_food = false;
    bool tech_grav = false;
};

// Remake map generator options (`opt.galaxy.*`, docs/design/rule-options.md). All false = the 1.31 generator exactly
// (the same draws in the same order); an option that is on changes the draws too, so the galaxy of a seed differs.
// New options (also the ones of larger galaxies and more players, #163) are added here and in galaxy_options_from.
struct GalaxyOptions {
    bool no_wormholes = false;           // no wormhole pairs
    bool no_black_holes = false;         // no black hole stars
    bool no_nebulae = false;             // no nebulae
    bool no_orion = false;               // no Orion system (star 0 stays an ordinary star)
    bool no_splinter_worlds = false;     // no splinter colony specials
    bool no_space_monsters = false;      // no space monsters (guarded systems)
    bool rich_neighbour_planet = false;  // the planet near each home is at least large and mineral rich
    bool richer_home_systems = false;    // every home system is guaranteed 4 planets instead of 3 attempts
    bool star_cluster = false;           // the stars of the size on the map of the next smaller size (#239)
    // In the form of a wide window, with more stars on a map larger by as much (#432, #1083, #1430, #1683).
    GalaxyShape shape = GalaxyShape::original;
    // The wide shapes as they were made until 2026-12-26: the same stars and area, wider and lower. Only campaigns and
    // games of that time ask for it (sim::earlier_shape).
    bool shape_same_stars = false;
    // The stars in percent of the original's, one of kStarPercents: more of them on a map that grows with them (#163,
    // #435), fewer on the original's map (#1693).
    int stars_percent = 100;
    // The stepped settings (sim/galaxy_settings.hpp): 0 as 1.31, below it less, above it more. Bodies per star, special
    // systems and space monsters go from -3 (very rare) to +3 (abundant), the others from -1 to +1.
    std::int8_t planets = 0;         // the body table's row moved
    std::int8_t planet_size = 0;     // the size roll moved by 2
    std::int8_t minerals = 0;        // the mineral table's row moved by 3
    std::int8_t climate = 0;         // -1 climates without food twice as likely, +1 those with food
    std::int8_t specials = 0;        // the chance of a special system
    std::int8_t space_monsters = 0;  // the chance of a space monster per star
    std::int8_t home_distance = 0;   // -1 half the squared minimum distance, +1 up to twice it where the map allows
    bool five_planet_homes = false;  // every home system gets 5 planets
    // fix.galaxy.home_planet_minimum (a fix, not a map option): after the 1.31 attempts, further attempts go on until
    // every home system has at least 2 planets; the draws of the 1.31 attempts are unchanged.
    bool home_planet_minimum = false;
    // fix.galaxy.nebula_kind_repeat: a nebula kind already drawn is drawn again, so that no two nebulae look the same.
    bool distinct_nebula_kinds = false;
    // fix.galaxy.generator_quirks: the food world of a home is searched with a list of its own, the planet limit looks
    // at the body it removes, the number of the monsters is the original's and their distance is worked out in galaxy
    // units.
    bool fix_generator_quirks = false;
    // fix.newgame.advanced_start_lists: the planet lists of the advanced start per empire, without stale records, and
    // an unfinished round is taken back completely.
    bool fix_advanced_start_lists = false;
    // fix.galaxy.lone_wormhole: a wormhole that finds no partner is none, instead of one to the guarded star (star 0).
    bool fix_lone_wormhole = false;
    // fix.galaxy.nebula_mark: a star lies in a nebula when at least half of the space around it is cloud on the map.
    bool fix_nebula_mark = false;
    // fix.galaxy.neighbour_promise: the planet promised near each home can be settled at once: it is not guarded, no
    // black hole lies in between, and no later step takes it away.
    bool fix_neighbour_promise = false;

    [[nodiscard]] bool wide() const noexcept { return shape != GalaxyShape::original; }
    [[nodiscard]] bool any() const noexcept {
        return no_wormholes || no_black_holes || no_nebulae || no_orion || no_splinter_worlds || no_space_monsters ||
               rich_neighbour_planet || richer_home_systems || star_cluster || stars_percent != 100 || wide() ||
               planets != 0 || planet_size != 0 || minerals != 0 || climate != 0 || specials != 0 ||
               home_distance != 0 || space_monsters != 0 || five_planet_homes || home_planet_minimum ||
               distinct_nebula_kinds || fix_generator_quirks || fix_advanced_start_lists || fix_lone_wormhole ||
               fix_nebula_mark || fix_neighbour_promise;
    }
};

// The original's star table slots: a star record holds one lane bit per slot (+0x1F..+0x27), so stars from this
// number on (a larger Remake galaxy, #163) have no bit there and their lanes are tested from the geometry.
inline constexpr int kOriginalStarSlots = 72;
inline constexpr int kOrbitsPerStar = 5;

// A star's number is a byte in the planet and star records, and 0xFF means none.
inline constexpr int kMostStars = 254;
// The steps of GalaxyOptions::stars_percent, in the order the windows show them.
inline constexpr std::array<int, 8> kStarPercents{50, 75, 100, 125, 150, 175, 200, 300};  // not an empire

// The pixels of the map in the windows the shapes are made for, in the order of GalaxyShape: 640, 854, 1148 and 1280
// columns (the most the automatic picture size gives) and 480 lines (ui::MapLayout::area, docs/design/widescreen.md).
inline constexpr std::array<int, 4> kShapeColumns{506, 720, 1014, 1146};
inline constexpr int kShapeLines = 400;

// The size of the galaxy a new game gets (docs/design/large-galaxies.md): the size table's row of the rule set, or,
// with `stars_percent`, more stars on a map 1.1 to 1.8 times as wide and high or fewer on the same; with `star_cluster`
// the map is the one of the next smaller size, placed at three quarters of its scale so that the stars fit (1.40b23's
// "cluster" is this for the largest size: 71 stars on the map of the second largest at scale 15 instead of 20). With a
// wide `shape` there are 1.44, 1.96 or 3.06 times the stars on a map of as many times the area, so neighbours stand as
// far apart, and the map has the form of the map window it is made for (kShapeColumns x kShapeLines), so that the
// outermost stars are as far from the frame on all four sides (#1683). When that gives more than kMostStars, the galaxy
// has these and gets smaller on both sides, so that the distances stay. `shape_as_high`: as made from 2026-12-26 to 27,
// as high as the original's map and only wider (GalaxySettings::shape_as_high). Positions are placed at the row's own
// map scale
// (`scale`, so stars keep the original's spacing in pixels); the whole map is shown at `whole_scale`. The star table
// gets `star_slots` records (the stars plus the free map point record, at least the original's 72) and the planet table
// five per star slot.
struct GalaxyDimensions {
    int stars = 0;
    int stars_wanted = 0;  // what the settings ask for; more than `stars` when the galaxy cannot hold them
    int cols = 0;          // placement grid
    int rows = 0;
    int extent_x = 0;  // galaxy units, 30 per parsec
    int extent_y = 0;
    int even_x = 0;  // the same area in the original's shape: the distances between homes and monsters come from it
    int even_y = 0;
    int scale = 0;        // map scale of the placement (tenths: pixels = units * 10 / scale)
    int whole_scale = 0;  // map scale that shows the whole galaxy at 640 columns (= scale for the original's sizes)
    int map_width = 0;    // the map in pixels at the placement scale (506 x 400 for the original's sizes)
    int map_height = 0;
    int star_slots = 0;
    int planet_slots = 0;
    int planet_limit = 0;  // most bodies other than gas giants (the colony table must hold them)
    int edge = 0;          // units the outermost stars keep from all four sides; 0 = the original's own limits
    friend bool operator==(const GalaxyDimensions&, const GalaxyDimensions&) = default;
};
[[nodiscard]] GalaxyDimensions galaxy_dimensions(const GalaxyRules& rules, std::uint8_t size,
                                                 const GalaxyOptions& options, bool shape_as_high = false);
// The same with the tables of a game, for the windows before one.
using DimensionsOf = std::function<GalaxyDimensions(std::uint8_t size, const GalaxyOptions& options)>;

// The most empires a galaxy holds, 3 to 13 (#585, docs/design/more-empires.md "What step 8 built"): a table made by
// measurement, not a rule. Up to 8 are never refused, as in the original, which makes maps until their homes have room.
[[nodiscard]] int most_empires(std::uint8_t size, const GalaxyOptions& options) noexcept;

// With more than 8 empires the generator gives up after this many maps without room for the homes; its error is then
// exactly kNoPlaceForHomes, so that the program can say it in the player's language.
inline constexpr int kMostTries = 50;
// The most maps for the homes (up to 8 empires), maps for the stars and rounds until all stars are in reach (#937):
// with the shipped tables 5, 12 and 5 were the most counted (docs/re/galaxy-generator.md "Loops and their limits").
inline constexpr std::uint64_t kMostMaps = 1000;
inline constexpr std::string_view kNoPlaceForHomes = "no map with enough room for the homes of all empires was found";

// The generator options a list of enabled rule option ids switches on (other ids are ignored).
[[nodiscard]] GalaxyOptions galaxy_options_from(const std::vector<std::string>& enabled_rule_options);

// What the generator is asked for.
struct GalaxySettings {
    std::uint32_t seed = 0;              // the galaxy seed
    std::uint8_t size = 1;               // 0 small .. 3 huge
    std::uint8_t age = 1;                // 0 mineral rich, 1 average, 2 organic rich
    std::uint8_t players = 5;            // 1..13; from 9 on with the codes of 13 empires
    std::uint8_t difficulty = 0;         // 0 tutor .. 4 impossible
    std::uint8_t tech = 1;               // start option: 0 pre-warp, 1 average, 2 advanced (extra colonies)
    std::vector<RaceTraits> races{};     // one per player; empty = plain traits
    std::vector<std::int8_t> leaders{};  // state byte of the 67 leaders before the step, -1 = free; empty = all free
    GalaxyOptions options{};             // Remake options; default = the original generator
    // Advanced start: the leaders the empires are offered, drawn between the wormholes and the stranded leaders
    // ((leader, empire); sim::start_leader_offers). They are not free for the stranded leaders. Empty = no such draws.
    std::function<std::vector<std::pair<std::int32_t, std::int32_t>>(Rng&)> leader_offers{};
    bool secret_players = false;  // a random number of empires (#705): the usual log does not name it (#1263)
    // With rich_neighbour_planet and fix_neighbour_promise together: the improved planet may be out of reach, as in all
    // games until 2026-12-27 (#1485). A campaign's map with a fixed seed asks for it, so it stays the map it was.
    bool rich_neighbour_any = false;
    // A wide galaxy as high as the original's and only wider, as made from 2026-12-26 to 27 (#1430). A campaign's map
    // with a fixed seed asks for it, too (#1683).
    bool shape_as_high = false;
    // Space monsters as in all games until 2026-12-27 (#1760): with fix_generator_quirks a distance between them that
    // leaves room for one or two, and for "more" (GalaxyOptions::space_monsters 1) three times the chance. Asked for by
    // the same maps.
    bool monsters_as_before = false;
    // The planet limit takes Orion's planet and planets with a find away like any other, as in all games until
    // 2026-12-30 (#2634, #2635). Asked for by the same maps and by Classic, whose repair does not speak of it.
    bool limit_as_before = false;
    // A number of its own for every draw (Rng::set_draws): then the seed decides nothing. Null = the original's way.
    DrawSource* draws = nullptr;
};

// One star of a new galaxy.
struct GeneratedStar {
    std::int32_t name_index = 0;  // index into GalaxyInputs::star_names (home stars and Orion are renamed by the game)
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::uint8_t size = 0;
    std::int8_t owner = -1;  // home of this player; -1 none (the original leaves 0 at the first player's home only)
    std::uint8_t picture = 0;
    StarClass spectral = StarClass::blue;
    std::uint8_t special = 0;
    std::int16_t wormhole = -1;                   // partner star, 0 = none found, -1 = no wormhole
    std::array<std::int16_t, 5> orbits{};         // planet index per orbit, -1 empty
    std::array<std::uint8_t, 9> blocked_lanes{};  // bit j < 72 = the lane to star j passes a black hole
    std::uint8_t visited = 0;
    std::uint8_t in_nebula = 0;
};

// One body of a system.
struct GeneratedPlanet {
    std::int16_t colony = -1;  // colony index, -1 none
    std::uint8_t star = 0;
    std::uint8_t orbit = 0;
    std::uint8_t kind = 0;  // 1 asteroids, 2 gas giant, 3 planet
    std::uint8_t size = 0;
    std::uint8_t gravity = 0;
    std::uint8_t zone = 0;
    std::uint8_t climate = 0;
    std::uint8_t picture = 0;
    std::uint8_t minerals = 0;
    std::uint8_t food = 0;
    std::uint8_t farms = 0;
    std::uint8_t special = 0;
};

// The generator's result.
struct GeneratedGalaxy {
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    GalaxyDimensions dimensions{};  // star count, slots and map scales the galaxy was made with
    std::vector<GeneratedStar> stars{};
    std::vector<GeneratedPlanet> planets{};
    // Records behind the last planet that are not empty: a new planet for an orbit that already has a body is made in
    // the first free record and copied over the body, and the original leaves the first copy in the table.
    std::vector<GeneratedPlanet> planet_leftovers{};
    std::vector<Nebula> nebulae{};
    // The four nebula records as a save holds them: a pass of the generator that was given up can leave a record behind
    // those in use.
    std::array<Nebula, 4> nebula_slots{};
    std::vector<std::int32_t> home_planets{};  // planet index of each player's home world, -1 none
    std::vector<std::pair<std::int32_t, std::int32_t>>
        colonies{};                           // (owner, planet) in creation order (homes, then extra)
    std::vector<std::int32_t> food_worlds{};  // food world star of each player, -1 none
    std::vector<std::int8_t> leaders{};       // leader states after the step (5 = stranded)
    std::vector<std::pair<std::int32_t, std::int32_t>> stranded{};  // (leader, star)
    std::uint8_t monster_ships = 0;  // ship table records of the monsters and the Orion guardian (start fleets)
    // The same ships by star and owner code (the guardian and the monsters of the game's layout, empire_layout.hpp),
    // in ship table order.
    std::vector<std::pair<std::int32_t, std::int32_t>> monster_list{};
    std::uint64_t draws = 0;                                      // rnd calls, for parity runs
    int tries = 1;                                                // maps made until all homes had room
    std::uint64_t star_maps = 0;                                  // the most maps begun until all stars had a place
    std::uint64_t reach_rounds = 0;                               // the most rounds until every star was in reach
    std::vector<std::pair<std::int32_t, std::int32_t>> offers{};  // (leader, empire) of GalaxySettings::leader_offers
    std::uint32_t rng_after = 0;  // the stream after the last draw (the advanced start's fleets go on with it)
};

// Runs the generator. Errors (bad settings, data that does not fit, an internal limit reached) say what and where.
[[nodiscard]] Expected<GeneratedGalaxy, std::string> generate_galaxy(const GalaxyRules& rules,
                                                                     const GalaxyInputs& inputs,
                                                                     const GalaxySettings& settings);

// Does the segment (x1,y1)-(x2,y2) pass within r of (cx, cy)? The original's integer test (also used by the fleet
// movement code for the black hole path test).
[[nodiscard]] bool lane_near_circle(std::int64_t cx, std::int64_t cy, std::int64_t r, std::int64_t x1, std::int64_t y1,
                                    std::int64_t x2, std::int64_t y2);

// The lane mark of the generator for two stars of a galaxy (index order as the generator tests them): true when
// neither is a black hole and the lane passes within `radius` of one. `x`, `y` and `black_hole` give star i's position
// and class. Used for stars from kOriginalStarSlots on, whose bits do not fit the star record.
template <class X, class Y, class Hole>
[[nodiscard]] bool lane_marked(int count, int a, int b, std::int64_t radius, X x, Y y, Hole black_hole) {
    if (a == b || a < 0 || b < 0 || a >= count || b >= count || black_hole(a) || black_hole(b)) {
        return false;
    }
    const int i = a > b ? a : b;  // the generator tests (later star, earlier star)
    const int j = a > b ? b : a;
    for (int h = 0; h < count; ++h) {
        if (black_hole(h) && lane_near_circle(x(h), y(h), radius, x(i), y(i), x(j), y(j))) {
            return true;
        }
    }
    return false;
}

}  // namespace openmoo2::sim
