// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The orders that only scripts of mods give (#2802, docs/design/scripting.md section 12): research points, people, what
// a planet has. Each is checked before the first change, and the sums of the empire are worked out again behind it.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <functional>
#include <string>
#include <vector>

#include "mission_orders.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "turn_campaign.hpp"

namespace openmoo2::sim {
namespace {

// Offsets in the records (docs/re/formats/save.md).
constexpr int kEliminated = 0x24, kResearchStore = 0x1EB, kResearchField = 0x321;
constexpr int kStarSpecial = 0x28, kStarOrbits = 0x4A, kStarFindTold = 0x70, kOrbits = 5;
constexpr int kPlanetColony = 0, kPlanetKind = 4, kPlanetSpecial = 0x0F, kKindPlanet = 3;
constexpr int kColonyOwner = 0, kColonyPlanet = 2, kColonyOutpost = 6, kColonyPeople = 0x0A;
constexpr std::array<int, kPlanetSpecialCount> kSpecialCodes{0, 4, 5, 10};  // in the order of PlanetSpecial
constexpr int kArtifacts = 10;
constexpr std::int64_t kMostPoints = 1'000'000;
constexpr std::int64_t kMostStored = 1'000'000'000;  // far from the end of the number, which the next turns add to

// Whether the code is one of these: a planet has it and nothing else hangs on it.
bool is_value(int code) {
    return std::ranges::find(kSpecialCodes, code) != kSpecialCodes.end();
}

// The planet at the place named in the order, -1 none.
int planet_of(const TurnState& game, const CampaignOrder& o) {
    if (o.star < 0 || o.star >= game.num_stars || o.orbit < 0 || o.orbit >= kOrbits) {
        return -1;
    }
    const int planet = game.stars.i16(o.star, kStarOrbits + 2 * o.orbit);
    return planet >= 0 && planet < game.num_planets ? planet : -1;
}

// Its colony, outposts included, -1 none.
int colony_on(const TurnState& game, int planet) {
    const int colony = game.planets.i16(planet, kPlanetColony);
    return colony >= 0 && colony < game.num_colonies ? colony : -1;
}

std::string research_fault(const TurnState& game, const CampaignOrder& o) {
    if (o.amount < 1 || o.amount > kMostPoints) {
        return std::format("{} research points, 1 to {} are allowed", o.amount, kMostPoints);
    }
    return game.players.u8(o.who, kResearchField) != 0 ? std::string{}
                                                       : std::format("empire {} works on no field", o.who);
}

std::string people_fault(const TurnState& game, const CampaignOrder& o, int planet) {
    if (o.amount == 0 || std::abs(o.amount) > kMissionPeople) {
        return std::format("{} people, 1 to {} or as many less are allowed", o.amount, kMissionPeople);
    }
    const int colony = colony_on(game, planet);
    if (colony < 0 || game.colonies.i8(colony, kColonyOwner) != o.who ||
        game.colonies.u8(colony, kColonyOutpost) != 0) {
        return std::format("empire {} has no colony at star {}, place {}", o.who, o.star, o.orbit);
    }
    const int people = game.colonies.u8(colony, kColonyPeople);
    return people == 0 || (people == 1 && o.amount < 0)
               ? std::format("the colony at star {}, place {}, has {} people", o.star, o.orbit, people)
               : std::string{};
}

// Only values: no natives, no colony that waits to be found, nothing of a monster or of the home of the story, and no
// find that an empire still gets or is about to be told of (the turn clears those with all that the planets have).
std::string special_fault(const TurnState& game, const CampaignOrder& o, int planet) {
    if (o.number < 0 || o.number >= kPlanetSpecialCount) {
        return std::format("there is no special {}", o.number);
    }
    if (game.planets.u8(planet, kPlanetKind) != kKindPlanet) {
        return std::format("star {} has no planet to live on at place {}", o.star, o.orbit);
    }
    const int planet_has = game.planets.u8(planet, kPlanetSpecial), star_has = game.stars.u8(o.star, kStarSpecial);
    if (!is_value(planet_has) || !is_value(star_has) ||
        (star_has == kArtifacts && game.stars.u8(o.star, kStarFindTold) == 0)) {
        return std::format("what is at star {}, place {}, belongs to the game ({} and {})", o.star, o.orbit, planet_has,
                           star_has);
    }
    return guarded(game, o.star) ? std::format("star {} is guarded", o.star) : std::string{};
}

std::string add_people(TurnState& game, const TurnRules& rules, const CampaignOrder& o, int colony) {
    int came = 0;
    std::string error = run_ai_routine(game, rules, [&](Ai& ai) {
        came = ai.economy().change_people(colony, static_cast<int>(o.amount));
        ai.colony_calculation(colony);  // with its growth, what it gets from others and the sums of the empire
    });
    if (error.empty() && came == 0) {
        return std::format("the colony at star {}, place {}, is full", o.star, o.orbit);
    }
    OPENMOO2_LOG_DEBUG("sim", "script: {} of {} people for colony {}", came, o.amount, colony);
    return error;
}

// The star names what one of its planets has, for the lists of the game; it follows. Artifacts that a script puts there
// are told already: nobody finds technologies in them.
std::string set_special(TurnState& game, const TurnRules& rules, const CampaignOrder& o, int planet) {
    const int code = kSpecialCodes.at(static_cast<std::size_t>(o.number));
    game.planets.w8(planet, kPlanetSpecial, code);
    int named = code;
    for (int k = 0; k < kOrbits && named == 0; ++k) {  // nothing here any more: perhaps another planet has something
        const CampaignOrder there{.star = o.star, .orbit = k};
        if (const int other = planet_of(game, there); other >= 0) {
            const int has = game.planets.u8(other, kPlanetSpecial);
            named = is_value(has) ? has : 0;  // what is used up, or belongs to the game, never comes back this way
        }
    }
    game.stars.w8(o.star, kStarSpecial, named);
    if (named == kArtifacts) {
        game.stars.w8(o.star, kStarFindTold, 1);
    }
    const int colony = colony_on(game, planet);
    return colony >= 0 ? run_ai_routine(game, rules, [colony](Ai& ai) { ai.colony_calculation(colony); })
                       : std::string{};
}

// A number of the economy for every colony that is no outpost, by planet; 0 for every other planet.
std::vector<int> of_colonies(const TurnState& game, const TurnRules& rules,
                             const std::function<int(const Economy&, int colony, int planet, int owner)>& number) {
    std::vector<int> out(static_cast<std::size_t>(std::max(game.num_planets, 0)), 0);
    TurnState copy = game;  // the economy works on tables of its own
    (void)run_ai_routine(copy, rules, [&](Ai& ai) {
        for (int c = 0; c < game.num_colonies; ++c) {
            const int owner = game.colonies.i8(c, kColonyOwner), planet = game.colonies.i16(c, kColonyPlanet);
            if (owner >= 0 && owner < game.num_players && planet >= 0 && planet < game.num_planets &&
                game.colonies.u8(c, kColonyOutpost) == 0 && colony_on(game, planet) == c) {
                out[static_cast<std::size_t>(planet)] = number(ai.economy(), c, planet, owner);
            }
        }
    });
    return out;
}

}  // namespace

std::string script_order_fault(const TurnState& game, const CampaignOrder& o) {
    const bool empire = o.kind != CampaignOrderKind::set_special;
    if (empire && (o.who < 0 || o.who >= game.num_players || game.players.u8(o.who, kEliminated) != 0)) {
        return std::format("empire {} is not in the game", o.who);
    }
    if (o.kind == CampaignOrderKind::give_research) {
        return research_fault(game, o);
    }
    const int planet = planet_of(game, o);
    if (planet < 0) {
        return std::format("star {} has no planet at place {}", o.star, o.orbit);
    }
    return o.kind == CampaignOrderKind::add_people ? people_fault(game, o, planet) : special_fault(game, o, planet);
}

std::string apply_script_order(TurnState& game, const TurnRules& rules, const CampaignOrder& o) {
    if (o.kind == CampaignOrderKind::give_research) {
        const std::int64_t now = static_cast<std::int32_t>(game.players.u32(o.who, kResearchStore));
        game.players.w32(o.who, kResearchStore, std::max(now, std::min(now + o.amount, kMostStored)));
        return {};
    }
    const int planet = planet_of(game, o);
    return o.kind == CampaignOrderKind::add_people ? add_people(game, rules, o, colony_on(game, planet))
                                                   : set_special(game, rules, o, planet);
}

std::vector<int> room_for_people(const TurnState& game, const TurnRules& rules) {
    return of_colonies(game, rules, [](const Economy& e, int colony, int, int) { return e.room_for_own(colony); });
}

std::vector<int> most_people(const TurnState& game, const TurnRules& rules) {
    return of_colonies(game, rules,
                       [](const Economy& e, int, int planet, int owner) { return e.max_population(planet, owner); });
}

}  // namespace openmoo2::sim
