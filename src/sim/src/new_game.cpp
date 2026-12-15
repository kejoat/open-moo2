#include "openmoo2/sim/new_game.hpp"

#include <algorithm>

#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

std::uint8_t option_value_count(OptionKind kind) noexcept {
    switch (kind) {
        case OptionKind::difficulty:
            return kDifficultyCount;
        case OptionKind::galaxy_size:
            return kGalaxySizeCount;
        case OptionKind::galaxy_age:
            return kGalaxyAgeCount;
        case OptionKind::players:
            return static_cast<std::uint8_t>(kMaxPlayersChoice - kMinPlayers + 1);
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

void cycle_option(NewGameSettings& s, OptionKind kind) noexcept {
    const auto next = static_cast<std::uint8_t>((option_index(s, kind) + 1U) % option_value_count(kind));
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

RaceTraits race_traits_from_picks(const std::array<std::int8_t, 31>& p) noexcept {
    // Pick byte k is player record byte +0x89F + k (galaxy generator: +0x8A9 low gravity .. +0x8B1 no food world).
    RaceTraits t;
    t.low_gravity = p[10] != 0;
    t.high_gravity = p[11] != 0;
    t.aquatic = p[12] != 0;
    t.large_home = p[14] != 0;
    t.minerals = p[15];
    t.artifacts = p[16] != 0;
    t.no_food = p[18] != 0;
    return t;
}

std::vector<std::uint8_t> assign_races(std::uint8_t human, std::uint8_t players, std::uint32_t seed) {
    std::vector<std::uint8_t> out;
    std::array<bool, kRaceCount> used{};
    const std::uint8_t first = human < kRaceCount ? human : 0;
    out.push_back(first);
    used[first] = true;
    Rng rng(seed);
    while (out.size() < players) {
        // The k-th unused race, k drawn from the number of unused races.
        const auto free_count = static_cast<std::uint32_t>(std::count(used.begin(), used.end(), false));
        if (free_count == 0) {
            out.push_back(static_cast<std::uint8_t>(rng.rnd(kRaceCount) - 1));
            continue;
        }
        std::uint32_t k = rng.rnd(free_count) - 1;
        for (std::uint8_t r = 0; r < kRaceCount; ++r) {
            if (!used[r] && k-- == 0) {
                used[r] = true;
                out.push_back(r);
                break;
            }
        }
    }
    return out;
}

GalaxySettings make_galaxy_settings(const NewGameSettings& s, const std::vector<std::uint8_t>& player_races,
                                    const std::vector<RaceTraits>& race_traits, std::uint32_t seed) {
    GalaxySettings g;
    g.seed = seed;
    g.size = s.galaxy_size;
    g.age = s.galaxy_age;
    g.players = s.players;
    g.difficulty = s.difficulty;
    for (const std::uint8_t r : player_races) {
        g.races.push_back(r < race_traits.size() ? race_traits[r] : RaceTraits{});
    }
    return g;
}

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
