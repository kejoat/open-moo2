// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What lies ahead of an empire, asked without an order (#2847): its money, its food and its people when everything in
// its building lists is finished, and what the first item of a colony would cost. Both borrow the tables of a state
// that is only looked at.
#include <cstdint>
#include <optional>

#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// An empire as it is now and as it will be when the people have grown by a turn and everything in its building lists is
// finished at once. Of each number the worse of the two, so that what costs first and earns later counts as a cost.
struct EmpireAhead {
    std::int64_t income = 0;    // BC a turn: the lower earnings less the higher upkeep
    std::int64_t food = 0;      // what is left over, or missing
    std::int64_t starving = 0;  // how much its people shrink in a turn because something is missing; 0 = nobody starves
};

// The rules themselves finish the items and work out the empire again; nothing here knows what an item does. Only the
// upkeep of freighters is counted higher: as if all new ones were on their way. `state` is a copy of the game and is
// worth nothing afterwards.
[[nodiscard]] EmpireAhead empire_ahead(TurnState& state, const TurnRules& rules, PlayerId player);

// The BC that BUY of this colony would take now; nothing = it would be refused. The same checks as the order, without
// trying it on a copy of the game.
[[nodiscard]] std::optional<std::int32_t> price_to_buy(TurnState& state, const TurnRules& rules, PlayerId player,
                                                       std::uint16_t colony);

}  // namespace openmoo2::sim
