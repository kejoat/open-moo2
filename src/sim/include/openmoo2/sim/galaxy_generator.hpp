// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The galaxy generator of 1.31 (docs/re/galaxy-generator.md): builds the star and planet tables of a new game from the
// galaxy seed, with the same random draws in the same order as the original (ADR 0005). Pure integer code; rule values
// come in as GalaxyRules (data/rules), what the original reads from the player's data files (star names, label font,
// nebula pictures) as GalaxyInputs, filled by the content layer. Nothing of the player's data is stored in the repo.
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"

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

    [[nodiscard]] bool any() const noexcept {
        return no_wormholes || no_black_holes || no_nebulae || no_orion || no_splinter_worlds || no_space_monsters ||
               rich_neighbour_planet || richer_home_systems;
    }
};

// The generator options a list of enabled rule option ids switches on (other ids are ignored).
[[nodiscard]] GalaxyOptions galaxy_options_from(const std::vector<std::string>& enabled_rule_options);

struct GalaxySettings {
    std::uint32_t seed = 0;  // the galaxy seed
    std::uint8_t size = 1;   // 0 small .. 3 huge
    std::uint8_t age = 1;    // 0 mineral rich, 1 average, 2 organic rich
    std::uint8_t players = 5;
    std::uint8_t difficulty = 0;         // 0 tutor .. 4 impossible
    std::uint8_t tech = 1;               // start option: 0 pre-warp, 1 average, 2 advanced (extra colonies)
    std::vector<RaceTraits> races{};     // one per player; empty = plain traits
    std::vector<std::int8_t> leaders{};  // state byte of the 67 leaders before the step, -1 = free; empty = all free
    GalaxyOptions options{};             // Remake options; default = the original generator
};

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
    std::array<std::uint8_t, 9> blocked_lanes{};  // bit j of the 72 = the lane to star j passes a black hole
    std::uint8_t visited = 0;
    std::uint8_t in_nebula = 0;
};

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

struct GeneratedGalaxy {
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::vector<GeneratedStar> stars{};
    std::vector<GeneratedPlanet> planets{};
    std::vector<Nebula> nebulae{};
    std::vector<std::int32_t> home_planets{};  // planet index of each player's home world, -1 none
    std::vector<std::pair<std::int32_t, std::int32_t>>
        colonies{};                           // (owner, planet) in creation order (homes, then extra)
    std::vector<std::int32_t> food_worlds{};  // food world star of each player, -1 none
    std::vector<std::int8_t> leaders{};       // leader states after the step (5 = stranded)
    std::vector<std::pair<std::int32_t, std::int32_t>> stranded{};  // (leader, star)
    std::uint8_t monster_ships = 0;  // ship table records of the monsters and the Orion guardian (start fleets)
    // The same ships by star and owner code (10..14 the monster kinds, 9 the guardian), in ship table order.
    std::vector<std::pair<std::int32_t, std::int32_t>> monster_list{};
    std::uint64_t draws = 0;  // rnd calls, for parity runs
};

// Runs the generator. Errors (bad settings, data that does not fit, an internal limit reached) say what and where.
[[nodiscard]] Expected<GeneratedGalaxy, std::string> generate_galaxy(const GalaxyRules& rules,
                                                                     const GalaxyInputs& inputs,
                                                                     const GalaxySettings& settings);

// Does the segment (x1,y1)-(x2,y2) pass within r of (cx, cy)? The original's integer test (also used by the fleet
// movement code for the black hole path test).
[[nodiscard]] bool lane_near_circle(std::int64_t cx, std::int64_t cy, std::int64_t r, std::int64_t x1, std::int64_t y1,
                                    std::int64_t x2, std::int64_t y2);

}  // namespace openmoo2::sim
