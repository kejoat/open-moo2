// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What lies ahead of an empire, asked without an order (#2847): whether its people will starve, and what the first item
// of a colony would cost. Both borrow the tables of a state that is only looked at; no random draws.
#include <cstdint>
#include <optional>

#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// How much the people of the empire shrink at the end of this turn because food or industry is missing (the sum of the
// negative growth of its colonies, after food was shipped); 0 = nobody starves. The growth fields of `state` change.
[[nodiscard]] std::int64_t starvation_ahead(TurnState& state, const TurnRules& rules, PlayerId player);

// The BC that BUY of this colony would take now; nothing = it would be refused. The same checks as the order, without
// trying it on a copy of the game.
[[nodiscard]] std::optional<std::int32_t> price_to_buy(TurnState& state, const TurnRules& rules, PlayerId player,
                                                       std::uint16_t colony);

}  // namespace openmoo2::sim
