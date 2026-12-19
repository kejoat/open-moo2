// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The turn loop's leader shell for callers outside a turn (leader_orders.cpp; not part of the public interface): the
// leader routines run on the state's tables with the effects (recalculation, technology gain) the turn gives them.
#include <functional>
#include <string>

#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// Returns the error of a routine the original would not have left, empty when all went well.
[[nodiscard]] std::string run_leader_routine(TurnState& state, const TurnRules& rules,
                                             const std::function<void(Leaders&)>& fn);
void recalculate_star(TurnState& state, const TurnRules& rules, int star, int player);
void recalculate_empire(TurnState& state, const TurnRules& rules, int player);

}  // namespace openmoo2::sim
