// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What lies ahead of an empire and the price of an item, without an order (outlook.hpp).
#include "openmoo2/sim/outlook.hpp"

#include <algorithm>
#include <vector>

#include "command_support.hpp"
#include "economy_internal.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
using namespace econ;

namespace {

// Fields of a player (docs/re/economy.md "Empire sums", "Upkeep parts") and of a ship.
constexpr int kFreighters = 0x36, kEarnings = 0xAE, kFoodBalance = 0xB0, kUpkeep = 0xB4, kFreighterUpkeep = 0xBA;
constexpr int kShipOwner = 0x63, kShipNew = 0x80;
constexpr int kEventState = 1, kBuildings = 0x136;

// The sum of the negative growth of the colonies, as it is worked out.
std::int64_t starving(const EconomyState& st, const std::vector<int>& colonies) {
    const int kinds = layout_of(st.players).people_kinds();
    std::int64_t out = 0;
    for (const int c : colonies) {
        for (int r = 0; r < kinds; ++r) {
            out += std::max(-st.colonies.i16_of(c, cGrowth, r), 0);
        }
    }
    return out;
}

// What never ends leaves a building list, so that everything behind it is reached: trade goods, housing and "once
// more".
void only_what_ends(RecordTable& colonies, int c) {
    int to = 0;
    for (int k = 0; k < kQueueSlots; ++k) {
        const int q = colonies.i16(c, cQueue0 + 2 * k);
        if (q != kQueueEmpty && q != kQueueTradeGoods && q != kQueueHousing && q != kQueueRepeat) {
            colonies.w16(c, cQueue0 + 2 * to++, q);
        }
    }
    for (; to < kQueueSlots; ++to) {
        colonies.w16(c, cQueue0 + 2 * to, kQueueEmpty);
    }
    colonies.w8(c, cAutobuild, 0);
}

}  // namespace

EmpireAhead empire_ahead(TurnState& state, const TurnRules& rules, PlayerId player) {
    const int me = static_cast<int>(player);
    if (me >= state.num_players) {
        return {};
    }
    const cmd::EconomyLoan loan(state);
    EconomyState& st = state.economy_shell;
    Ai ai(st, rules.economy, rules.ai);
    Economy& economy = ai.economy();
    economy.use_spy_routine(true);
    economy.use_building_routines(true);
    std::vector<int> mine;
    for (const int c : economy.live_colonies()) {
        if (st.colonies.i8(c, cOwner) == me) {
            mine.push_back(c);
        }
    }
    const auto earnings = [&] { return std::int64_t{st.players.i16(me, kEarnings)}; };
    const auto upkeep = [&] { return std::int64_t{static_cast<std::int32_t>(st.players.u32(me, kUpkeep))}; };
    const auto food = [&] { return std::int64_t{st.players.i16(me, kFoodBalance)}; };

    // Now: the sums as the last order has left them, and who starves at the end of this turn.
    economy.food_shipping(me);
    for (const int c : mine) {
        economy.population_growth(c);
    }
    const std::int64_t earned = earnings(), spent = upkeep(), left = food(), now_starving = starving(st, mine);
    const int freighters = st.players.i16(me, kFreighters), freighters_cost = st.players.i16(me, kFreighterUpkeep);

    // Then. An event that stops the work somewhere ends one day.
    for (const int c : mine) {
        if (st.colonies.u8(c, cPops) != 0) {
            economy.apply_colony_changes(c, false);
        }
    }
    for (int e = 0; e < st.events.count(); ++e) {
        st.events.w8(e, kEventState, 0);
    }
    for (const int c : mine) {
        only_what_ends(st.colonies, c);
        for (int k = 0; k < kQueueSlots && economy.finish_first_item(c); ++k) {
            // A settlement base has found its planet; the next one would wait for that, and all behind it.
            st.colonies.w8(c, kBuildings + kColonyBaseBuilding, 0);
        }
    }
    for (int s = 0; s < st.num_ships; ++s) {
        if (st.ships.i8(s, kShipOwner) == me) {
            st.ships.w8(s, kShipNew, 0);  // a new ship counts from the turn after it
        }
    }
    ai.player_calculations(me);
    constexpr int kFreightersForOne = 2;  // BC: one for two that are on their way
    const std::int64_t all_moving = td(st.players.i16(me, kFreighters) - freighters, kFreightersForOne);
    const std::int64_t counted = st.players.i16(me, kFreighterUpkeep) - freighters_cost;
    const std::int64_t then_spent =
        upkeep() + std::max<std::int64_t>(all_moving - std::max<std::int64_t>(counted, 0), 0);
    return {.income = std::min(earned, earnings()) - std::max(spent, then_spent),
            .food = std::min(left, food()),
            .starving = std::max(now_starving, starving(st, mine))};
}

std::optional<std::int32_t> price_to_buy(TurnState& state, const TurnRules& rules, PlayerId player,
                                         std::uint16_t colony) {
    const int me = static_cast<int>(player), c = colony;
    if (me >= state.num_players || c >= state.num_colonies) {
        return std::nullopt;
    }
    const cmd::EconomyLoan loan(state);
    EconomyState& st = state.economy_shell;
    if (st.colonies.i8(c, cOwner) != me || st.colonies.u8(c, cInactive) != 0) {
        return std::nullopt;
    }
    Economy economy(st, rules.economy);
    const int left_over = rules.small.fix_bought_item_locked ? economy.left_over_production(c) : 0;
    if (st.colonies.u16(c, cCarry) != 0 && left_over == 0) {
        return std::nullopt;  // bought already in this turn
    }
    if (economy.blockaded(c)) {
        return std::nullopt;
    }
    const int item = st.colonies.i16(c, cQueue0);
    const int done = st.colonies.i16(c, cProgress) + left_over;
    const int price = item == kQueueTradeGoods || item == kQueueHousing ? 0 : economy.cost_to_buy(c, item, done);
    const auto treasury = static_cast<std::int32_t>(st.players.u32(me, pTreasury));
    return price <= 0 || price > treasury ? std::nullopt : std::optional{price};
}

}  // namespace openmoo2::sim
