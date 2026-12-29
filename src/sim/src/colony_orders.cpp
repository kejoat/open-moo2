// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A building sold (docs/re/colony-screen.md "Orders on the screen") and the check for a colonist's new job
// (docs/re/colony-jobs.md).
#include "openmoo2/sim/colony_orders.hpp"

#include <format>
#include <string>
#include <utility>
#include <vector>

#include "command_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/movement.hpp"
#include "pop_words.hpp"

namespace openmoo2::sim {

using namespace econ;
using namespace cmd;

namespace {

constexpr int kMostInRow = 41;      // a row with more takes nobody
constexpr int kColonySold = 0x167;  // u16: the stardate of the last sale
constexpr int kZoneBuilding = 45;   // slows foreign ships near its star
constexpr int kZoneStarMask = 0x39;
constexpr int kZoneOrbits = 0x4A;
constexpr int kZonePlanetColony = 0x00;
constexpr int kZonePlanetStar = 0x02;
constexpr int kZoneColonyPlanet = 0x02;
constexpr int kZoneShipTurns = 0x6D;
constexpr int kCapitalBuilding = 9;
// The colony's way with its conquered people.
constexpr int kKillConquered = 0;
constexpr int kIntegrate = 3;
constexpr int kNotAsked = 4;

// A refused order.
CommandResult refuse(CommandRefusal why, std::string message) {
    OPENMOO2_LOG_DEBUG("sim", "colony order refused ({}): {}", to_string(why), message);
    return {.refusal = why, .message = std::move(message)};
}

// The travel times of the other empires' fleets (0x10041C).
void fleet_etas(TurnState& ts, EconomyState& st, const TurnRules& rules, int owner, bool jumps_too) {
    MovementState& m = ts.movement_shell;
    m.num_ships = st.num_ships;
    m.num_stars = ts.num_stars;
    m.num_players = st.num_players;
    m.num_colonies = st.num_colonies;
    m.game_mode = ts.game_mode;
    m.restrict_mode = ts.diplomacy.flux_state;
    const auto lend = [&] {
        std::swap(m.players, st.players);
        std::swap(m.ships, st.ships);
        std::swap(m.leaders, st.leaders);
        std::swap(m.colonies, st.colonies);
        std::swap(m.planets, st.planets);
    };
    lend();
    m.take_stars(st.stars);
    (void)Movement(m, rules.movement, rules.leaders).recompute_etas(owner, jumps_too);
    lend();
    m.effects.clear();
}

}  // namespace

// One building per colony and turn, for half its cost; the colony is recalculated.
CommandResult sell_building(TurnState& ts, EconomyState& st, const TurnRules& rules, PlayerId player,
                            const SellBuilding& o) {
    const int c = o.colony;
    const int refund = building_refund(rules, o.building);
    if (o.building == kCapitalBuilding || o.building == 0 || o.building > 48) {
        return refuse(CommandRefusal::bad_item, std::format("colony {}: building {} cannot be sold", c, o.building));
    }
    if (st.colonies.u8(c, cBuildings + o.building) == 0) {
        return refuse(CommandRefusal::item_not_available, std::format("colony {} has no building {}", c, o.building));
    }
    const auto today = static_cast<std::uint16_t>(ts.stardate);
    if (st.colonies.u16(c, kColonySold) == today) {
        return refuse(CommandRefusal::already_sold, std::format("colony {}: a building was sold this turn", c));
    }
    st.colonies.w16(c, kColonySold, today);
    Ai ai(st, rules.economy, rules.ai);
    const ColonyAttackRules loss_rules{.economy = &rules.economy,
                                       .combat = &rules.combat,
                                       .design = &rules.design,
                                       .ai = &rules.ai,
                                       .leaders = &rules.leaders};
    ColonyAttackEnv env;
    env.colony_calculation = [&ai](int colony) { ai.colony_calculation(colony); };
    env.recompute_etas = [&](int owner, bool jumps_too) { fleet_etas(ts, st, rules, owner, jumps_too); };
    // The pop limit check after some buildings shuffles the colonists. The original's screen runs on a generator state
    // of its own and puts the game's back when it closes, so the sale never moves the game's draws.
    const auto generator = st.rng;
    ColonyLoss(st, loss_rules, env).remove_building(c, o.building);
    st.rng = generator;
    ai.colony_calculation(c);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: colony {}: building {} sold for {} BC", player, c, o.building, refund);
    st.players.w32(player, pTreasury,
                   static_cast<std::int64_t>(static_cast<std::int32_t>(st.players.u32(player, pTreasury))) + refund);
    return {.message = std::format("colony {}: building {} sold for {} BC", c, o.building, refund), .bc = refund};
}

void count_turns_of_others(TurnState& ts, const TurnRules& rules, int owner) {
    const EconomyLoan loan(ts);
    fleet_etas(ts, ts.economy_shell, rules, owner, true);  // as the sale itself counts them
}

void release_held_interdiction(TurnState& ts, const TurnRules& rules, int c) {
    if (c < 0 || c >= ts.num_colonies || ts.colonies.u8(c, cBuildings + kZoneBuilding) != 0) {
        return;
    }
    const int owner = ts.colonies.i8(c, 0);
    const int planet = ts.colonies.i16(c, kZoneColonyPlanet);
    if (owner < 0 || owner >= ts.num_players || planet < 0 || planet >= ts.planets.count()) {
        return;
    }
    const int star = ts.planets.u8(planet, kZonePlanetStar);
    const int bit = layout_of(ts.players).bit(owner);
    if (star >= ts.num_stars || (ts.stars.mask(star, kZoneStarMask) & bit) == 0) {
        return;
    }
    for (int orbit = 0; orbit < 5; ++orbit) {  // another colony of his there may still have the building
        const int p = ts.stars.i16(star, kZoneOrbits + 2 * orbit);
        const int other = p < 0 ? -1 : ts.planets.i16(p, kZonePlanetColony);
        if (other >= 0 && ts.colonies.i8(other, 0) == owner && ts.colonies.u8(other, cBuildings + kZoneBuilding) != 0) {
            return;
        }
    }
    // Only the ships whose count the zone changes get a new one; all others keep theirs to the byte.
    const auto counted = [&] {
        const RecordTable as_it_was = ts.ships;
        count_turns_of_others(ts, rules, owner);
        std::vector<int> out;
        for (int i = 0; i < ts.num_ships; ++i) {
            out.push_back(ts.ships.u8(i, kZoneShipTurns));
        }
        ts.ships = as_it_was;
        return out;
    };
    const std::vector<int> slowed = counted();
    ts.stars.remove_from_mask(star, kZoneStarMask, bit);
    const std::vector<int> free = counted();
    for (std::size_t i = 0; i < free.size(); ++i) {
        if (free[i] != slowed[i]) {
            ts.ships.w8(static_cast<int>(i), kZoneShipTurns, free[i]);
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "colony {}: the sale of building {} takes effect at star {}", c, kZoneBuilding, star);
}

// Refund of a sale, whether the conquered people's fate can still be chosen, and whether killing is allowed.
std::int32_t building_refund(const TurnRules& rules, std::uint8_t building) {
    return building < rules.economy.building_cost.size() && building != kCapitalBuilding
               ? rules.economy.building_cost[building] / 2
               : 0;
}

bool conquered_choice_open(const EconomyState& st, int c) {
    const int state = st.colonies.u8(c, cIntegrationState);
    return state == kKillConquered || state == kNotAsked;
}

bool may_annihilate(const EconomyState& st, int player) {
    const int government = st.players.u8(player, pGovernment);
    return government != 4 && government != 5;
}

// 0xCD969
CommandResult treat_conquered(EconomyState& st, const TurnRules& rules, PlayerId player, const TreatConquered& o) {
    const int c = o.colony;
    if (!conquered_choice_open(st, c)) {
        return refuse(CommandRefusal::not_possible,
                      std::format("colony {}: the conquered people become citizens already", c));
    }
    if (o.annihilate && !may_annihilate(st, player)) {
        return refuse(CommandRefusal::not_possible,
                      std::format("colony {}: the government of empire {} kills nobody", c, player));
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {}: colony {}: the conquered people are {}", player, c,
                       o.annihilate ? "killed" : "integrated");
    st.colonies.w8(c, cIntegrationState, o.annihilate ? kKillConquered : kIntegrate);
    Ai(st, rules.economy, rules.ai).colony_calculation(c);
    return {.message =
                std::format("colony {}: the conquered people {}", c, o.annihilate ? "are killed" : "become citizens")};
}

// May colonist k take the job: fixed kinds, food on the planet and the room in the row.
CommandResult cmd::check_new_job(const EmpireLayout& lay, const RecordTable& colonies, int c, int k, int job, int at,
                                 int coming) {
    const std::uint32_t pop = colonies.u32(c, cPopList + 4 * k);
    const int state = pop_state(lay, pop);
    if (state == 3 && job != 0) {
        return refuse(CommandRefusal::pop_locked, std::format("colony {}: colonist {} (kind 9) can only farm", c, k));
    }
    if (state == 4 && job != pop_job(pop)) {
        return refuse(CommandRefusal::pop_locked,
                      std::format("colony {}: colonist {} (kind 8) cannot change its job", c, k));
    }
    const int place = at < 0 ? c : at;
    int there = coming;
    for (int i = 0; i < colonies.u8(place, cPops); ++i) {
        const std::uint32_t other = colonies.u32(place, cPopList + 4 * i);
        there += (other & kPopEmployed) != 0 && pop_job(other) == job ? 1 : 0;
    }
    const int farms = colonies.u8(place, cHasFood);
    if (job == 0 && farms == 0) {
        return refuse(CommandRefusal::no_food_here,
                      std::format("colony {}: the planet grows no food, nobody can farm", place));
    }
    if (there > kMostInRow || (job == 0 && there >= farms)) {
        return refuse(
            CommandRefusal::job_full,
            std::format("colony {}: no place for more colonists in job {} ({} work there)", place, job, there));
    }
    return {};
}

}  // namespace openmoo2::sim
