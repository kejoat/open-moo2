// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The option cycles of the new game screen, the race's traits and the galaxy shown from a generated one.
#include "openmoo2/sim/new_game.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"

namespace openmoo2::sim {

// How many values an option has, which one is set, and the step to the next.
std::uint8_t option_value_count(OptionKind kind, std::uint8_t most_players) noexcept {
    switch (kind) {
        case OptionKind::difficulty:
            return kDifficultyCount;
        case OptionKind::galaxy_size:
            return kGalaxySizeCount;
        case OptionKind::galaxy_age:
            return kGalaxyAgeCount;
        case OptionKind::players:
            return static_cast<std::uint8_t>(most_players - kMinPlayers + 1);
        case OptionKind::tech_level:
            return kTechLevelCount;
    }
    return 1;
}

std::uint8_t option_index(const NewGameSettings& s, OptionKind kind) noexcept {
    switch (kind) {
        case OptionKind::difficulty:
            return s.difficulty;
        case OptionKind::galaxy_size:
            return s.galaxy_size;
        case OptionKind::galaxy_age:
            return s.galaxy_age;
        case OptionKind::players:
            return static_cast<std::uint8_t>(s.players - kMinPlayers);
        case OptionKind::tech_level:
            return s.tech_level;
    }
    return 0;
}

void cycle_option(NewGameSettings& s, OptionKind kind, std::uint8_t most_players) noexcept {
    const auto next = static_cast<std::uint8_t>((option_index(s, kind) + 1U) % option_value_count(kind, most_players));
    switch (kind) {
        case OptionKind::difficulty:
            s.difficulty = next;
            break;
        case OptionKind::galaxy_size:
            s.galaxy_size = next;
            break;
        case OptionKind::galaxy_age:
            s.galaxy_age = next;
            break;
        case OptionKind::players:
            s.players = static_cast<std::uint8_t>(next + kMinPlayers);
            break;
        case OptionKind::tech_level:
            s.tech_level = next;
            break;
    }
}

// The number of empires against the room of a galaxy.
void EmpireRoom::fit(std::uint8_t galaxy_size, const GalaxyOptions& options) noexcept {
    most = static_cast<std::uint8_t>(most_empires(galaxy_size, options));
    OPENMOO2_LOG_DEBUG("sim", "new game: galaxy size {}, stars {} %, cluster {}: {} empires wanted, room for {}",
                       galaxy_size, options.stars_percent, options.star_cluster, wanted, most);
}

void EmpireRoom::step(int by) noexcept {
    if (random) {
        if (by > 0) {
            random = false;
            wanted = kMinPlayers;
        }
        return;
    }
    if (by < 0 && players() == kMinPlayers) {
        random = true;
        return;
    }
    wanted = static_cast<std::uint8_t>(std::clamp(players() + by, int{kMinPlayers}, int{most}));
}

void EmpireRoom::cycle() noexcept {
    if (!random && players() == most) {
        random = true;
    } else {
        step(1);
    }
}

std::uint8_t draw_players(std::uint32_t seed, std::uint8_t least, std::uint8_t most) noexcept {
    if (least >= most) {
        return most;
    }
    // The bits of the seed are mixed first: seeds that follow each other shall not give numbers that lie together.
    std::uint32_t mixed = seed ^ 0x705B0D5EU;
    for (const std::uint32_t factor : {0x85EBCA6BU, 0xC2B2AE35U}) {
        mixed ^= mixed >> 16U;
        mixed = wrap_mul(mixed, factor);
    }
    Rng rng(mixed ^ (mixed >> 16U));
    return static_cast<std::uint8_t>(least - 1U + rng.rnd(most - least + 1U));
}

// The picks the galaxy generator and the advanced start read.
RaceTraits race_traits_from_picks(const std::array<std::int8_t, 31>& p) noexcept {
    // Pick byte k is player record byte +0x89F + k (galaxy generator: +0x8A9 light gravity .. +0x8B1 no food world).
    RaceTraits t;
    t.light_gravity = p[10] != 0;
    t.heavy_gravity = p[11] != 0;
    t.water_dweller = p[12] != 0;
    t.large_home = p[14] != 0;
    t.minerals = p[15];
    t.artifacts = p[16] != 0;
    t.no_food = p[18] != 0;
    // read by the advanced start's colony step (player record +0x8A0, +0x8AC, +0x8B0, +0x8B6)
    t.growth = static_cast<std::uint8_t>(p[1]);
    t.underground = p[13] != 0;
    t.poor_food = p[17] != 0;
    t.pollution_proof = p[23] != 0;
    return t;
}

// The generator's settings from the screen's.
GalaxySettings make_galaxy_settings(const NewGameSettings& s, const std::vector<RaceTraits>& traits,
                                    std::uint32_t seed) {
    GalaxySettings g;
    g.seed = seed;
    g.size = s.galaxy_size;
    g.age = s.galaxy_age;
    g.players = s.players;
    g.difficulty = s.drawn_difficulty();
    g.rich_neighbour_any = s.drawn_for.has_value();
    g.shape_as_high = s.drawn_for.has_value();
    g.monsters_as_before = s.drawn_for.has_value();
    g.limit_as_before = s.drawn_for.has_value();
    g.tech = s.tech_level;
    g.races = traits;
    g.races.resize(s.players);
    OPENMOO2_LOG_TRACE("sim", "new game: galaxy settings: seed {}, size {}, age {}, {} players, difficulty {}, tech {}",
                       g.seed, g.size, g.age, g.players, g.difficulty, g.tech);
    return g;
}

// A generated galaxy as the first player sees it, with names and the start fleet.
GalaxyView new_game_galaxy_view(const GeneratedGalaxy& galaxy, const std::vector<std::string>& star_names,
                                const std::vector<std::string>& home_names, std::uint8_t colour) {
    GalaxyView v;
    v.viewer = 0;
    v.width = galaxy.width;
    v.height = galaxy.height;
    v.nebulae = galaxy.nebulae;
    std::vector<std::string> names(galaxy.stars.size());
    for (std::size_t i = 0; i < galaxy.stars.size(); ++i) {
        const auto n = static_cast<std::size_t>(galaxy.stars[i].name_index);
        if (galaxy.stars[i].name_index >= 0 && n < star_names.size()) {
            names[i] = star_names[n];
        }
    }
    std::int32_t own_star = -1;
    for (std::size_t p = 0; p < galaxy.home_planets.size(); ++p) {
        const std::int32_t planet = galaxy.home_planets[p];
        if (planet < 0 || static_cast<std::size_t>(planet) >= galaxy.planets.size()) {
            continue;
        }
        const std::size_t star = galaxy.planets[static_cast<std::size_t>(planet)].star;
        if (star < names.size() && p < home_names.size()) {
            names[star] = home_names[p];
        }
        if (p == 0) {
            own_star = static_cast<std::int32_t>(star);
        }
    }
    for (std::size_t i = 0; i < galaxy.stars.size(); ++i) {
        const GeneratedStar& g = galaxy.stars[i];
        StarSight s{.x = static_cast<std::uint16_t>(g.x),
                    .y = static_cast<std::uint16_t>(g.y),
                    .size = g.size,
                    .spectral = g.spectral,
                    .name = names[i]};
        if (static_cast<std::int32_t>(i) == own_star) {
            s.name_tone = NameTone::owner;
            s.owner_colour = colour;
        }
        v.stars.push_back(std::move(s));
    }
    if (own_star >= 0) {
        // The start fleet orbits the home star; its icon shows the empire's colour (docs/re/new-game.md).
        FleetSight f;
        f.owner = 0;
        f.picture = colour;
        f.spot = FleetSpot::star_primary;
        f.star = static_cast<std::uint16_t>(own_star);
        f.ships = 1;
        v.fleets.push_back(f);
    }
    return v;
}

}  // namespace openmoo2::sim
