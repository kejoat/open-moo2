// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Famine ahead and the price of an item, without an order (outlook.hpp).
#include "openmoo2/sim/outlook.hpp"

#include <algorithm>

#include "command_support.hpp"
#include "economy_internal.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
using namespace econ;

std::int64_t starvation_ahead(TurnState& state, const TurnRules& rules, PlayerId player) {
    if (static_cast<int>(player) >= state.num_players) {
        return 0;
    }
    const cmd::EconomyLoan loan(state);
    EconomyState& st = state.economy_shell;
    Economy economy(st, rules.economy);
    const int me = static_cast<int>(player);
    economy.food_shipping(me);
    const int kinds = layout_of(st.players).people_kinds();
    std::int64_t out = 0;
    for (const int c : economy.live_colonies()) {
        if (st.colonies.i8(c, cOwner) != me) {
            continue;
        }
        economy.population_growth(c);
        for (int r = 0; r < kinds; ++r) {
            out += std::max(-st.colonies.i16_of(c, cGrowth, r), 0);
        }
    }
    return out;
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
