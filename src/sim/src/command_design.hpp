// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The ship design orders of the command layer (commands_design.cpp; not part of the public interface).
#include <optional>
#include <string>

#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim::cmd {

[[nodiscard]] CommandResult store_design_order(TurnState& ts, const TurnRules& rules, PlayerId player,
                                               const StoreDesign& order);

// The refit with a design of its own: why it is not allowed, and its way into the empire's scratch slot. `players` and
// `ships` are the tables the build queue order has lent to the economy shell.
[[nodiscard]] std::optional<std::string> check_refit_design(const RecordTable& players, const RecordTable& ships,
                                                            const TurnState& ts, const DesignRules& rules, int player,
                                                            int ship, const DesignSpec& spec);
void store_refit_design(RecordTable& players, const RecordTable& ships, const TurnState& ts, const DesignRules& rules,
                        int player, int ship, const DesignSpec& spec);

}  // namespace openmoo2::sim::cmd
