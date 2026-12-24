// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/battle_forecast.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
namespace {

// The ship record (docs/re/formats/save.md).
constexpr int kHull = 0x10;
constexpr int kKind = 0x11;
constexpr int kOwner = 0x63;
constexpr int kOfficer = 0x74;  // s16, -1 none
constexpr int kDamage = 0x7D;
constexpr int kStarMinefield = 0x3F;          // star record: the empires with a minefield there
constexpr std::uint32_t kSeed = 0x5EED0303U;  // fixed: the same sides give the same words

// Only what is known of a foreign ship stays.
void reduce(RecordTable& ships, const EmpireLayout& lay, int ship) {
    const int owner = ships.u8(ship, kOwner);
    if (lay.special(owner)) {
        ships.w16(ship, kOfficer, -1);
        ships.w8(ship, kDamage, 0);
        return;
    }
    const int hull = ships.u8(ship, kHull);
    const int kind = ships.u8(ship, kKind);
    std::fill_n(ships.bytes().begin() + static_cast<std::ptrdiff_t>(ship) * ships.record_size(), ships.record_size(),
                std::uint8_t{0});
    ships.w8(ship, kHull, hull);
    ships.w8(ship, kKind, kind);
    ships.w8(ship, kOwner, owner);
    ships.w16(ship, kOfficer, -1);
}

}  // namespace

std::optional<BattleForecast> forecast_battle(const EconomyState& state, const ForecastSides& sides, int num_stars,
                                              const CombatRules& combat, const DesignRules& design,
                                              const EconomyRules& economy, int runs) {
    // A side that is empty or names no ship: nothing to say.
    const auto exists = [&state](int ship) { return ship >= 0 && ship < state.ships.count(); };
    if (sides.attacker.empty() || sides.defender.empty() || runs <= 0 || !std::ranges::all_of(sides.attacker, exists) ||
        !std::ranges::all_of(sides.defender, exists)) {
        return std::nullopt;
    }
    // The attacker's knowledge: a copy with the defender's ships reduced.
    EconomyState known = state;
    for (const int ship : sides.defender) {
        reduce(known.ships, layout_of(known.players), ship);
    }
    // The forecast counts no defences of the system, and says so.
    if (sides.star >= 0 && sides.star < known.stars.count()) {
        known.stars.set_mask(sides.star, kStarMinefield, 0);
    }
    BattleFight fight;
    fight.attacker = known.ships.u8(sides.attacker.front(), kOwner);
    fight.defender = known.ships.u8(sides.defender.front(), kOwner);
    fight.star = sides.star;
    fight.fa = sides.attacker;
    fight.fd = sides.defender;
    BattleForecast out{.runs = runs};
    // Each run fights on a fresh copy with its own generator.
    for (int i = 0; i < runs; ++i) {
        EconomyState copy = known;
        copy.rng = Rng{kSeed + static_cast<std::uint32_t>(i) * 2654435761U};
        CampaignCombatEnv env;
        env.officer_level = [&copy, &economy](int leader) { return Economy(copy, economy).officer_level(leader); };
        // 1: no tactical battles, so no ship of an empire asks for its design's structure.
        if (campaign_strategic_combat(copy, fight, num_stars, 1, combat, design, env) > 0) {
            ++out.wins;
        }
    }
    if (out.wins * 5 >= runs * 4) {
        out.chance = BattleChance::good;
    } else if (out.wins * 5 <= runs) {
        out.chance = BattleChance::poor;
    }
    OPENMOO2_LOG_DEBUG("sim", "battle forecast at star {}: empire {} wins {} of {} trial battles", sides.star,
                       fight.attacker, out.wins, runs);
    return out;
}

}  // namespace openmoo2::sim
