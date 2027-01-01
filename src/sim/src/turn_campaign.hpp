// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The turn loop's routines for the orders of a campaign (campaign_orders.cpp; not part of the public interface): they
// run between two turns on the state's tables. They leave no report, no note and no draw behind: the random stream of
// the game is the same with and without them.
#include <array>
#include <cstdint>
#include <functional>
#include <string>

#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// Each returns the error of a routine the original would not have left, empty when all went well.
[[nodiscard]] std::string run_ai_routine(TurnState& state, const TurnRules& rules, const std::function<void(Ai&)>& fn);
[[nodiscard]] std::string run_movement_routine(TurnState& state, const TurnRules& rules,
                                               const std::function<void(Movement&)>& fn);
[[nodiscard]] std::string run_diplomacy_routine(TurnState& state, const TurnRules& rules,
                                                const std::function<void(Diplomacy&)>& fn);
// The ship of a raid (#2928) as the game designs it: of the invaders with the size `which`, or the monster of owner
// `which`. `crew` gets the level and the experience of its crew.
[[nodiscard]] std::array<std::uint8_t, 0x63> raid_design(TurnState& state, const TurnRules& rules, bool invaders,
                                                         int which, std::array<int, 2>& crew);
// The empire knows the technology from now on, with everything that hangs on it (designs, marks, sums).
[[nodiscard]] std::string run_technology_gain(TurnState& state, const TurnRules& rules, int empire, int technology);
// The same on the battle step's tables, as a technology taken with a colony or from the guardian comes.
[[nodiscard]] std::string run_captured_technology(TurnState& state, const TurnRules& rules, int empire, int technology);
// An open field of research that is finished on this map from the start on, or a repeatable one with its levels
// (Research::bring_field).
[[nodiscard]] std::string run_field_brought(TurnState& state, const TurnRules& rules, int empire, int field, int levels,
                                            bool behind);
// A technology is locked for the empire or free again, or the empire does not know it any more, with everything that
// hangs on it (Research::lock_app, take_app).
[[nodiscard]] std::string run_technology_lock(TurnState& state, const TurnRules& rules, int empire, int technology,
                                              bool locked);
[[nodiscard]] std::string run_technology_loss(TurnState& state, const TurnRules& rules, int empire, int technology);
// The stored designs of every human get the price these rules give them, without a draw. Computer players keep theirs
// until their next technology: they make their designs with draws (#1982).
[[nodiscard]] std::string run_design_prices(TurnState& state, const TurnRules& rules);
// A trade or research treaty as the audience signs it (commands_diplomacy.cpp).
void sign_agreement(TurnState& state, const TurnRules& rules, int a, int b, bool research);

}  // namespace openmoo2::sim
