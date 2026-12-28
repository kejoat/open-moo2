// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the texts and readouts of the colony screen (issue #244) and to the head of a colony's build
// queue (shared with the colonies list). Only reads.
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/colony_panel_view.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::save {

// The colony must be a used slot (the callers checked it with to_colony_view). `left_over_counts`
// (sim::ViewOptions::left_over_production): production left over from a bought item that is gone is added to the
// progress of the first item; else the item counts as bought, as in 1.31. A bought item's progress holds what was paid
// as well (with `left_over_counts`; else at least its cost), and its turns are counted from that (#2027).
[[nodiscard]] sim::QueueHead queue_head(const SaveFile& save, const sim::Economy& economy, std::uint16_t colony,
                                        bool left_over_counts = false);

// Name and look of `item`, a queue code or the last completed item of `colony`; no cost and no time.
[[nodiscard]] sim::QueueHead queue_item(const SaveFile& save, std::uint16_t colony, std::int16_t item);

// The planet's place among the star's planets: the occupied orbit slots up to and including its own (1-based).
[[nodiscard]] std::size_t planet_place(const Star& star, std::uint16_t planet) noexcept;

// The colony screen's panel for one colony. `options`: `left_over_production` as in queue_head, and whether the planets
// beside it tell the orders of other humans.
[[nodiscard]] Expected<sim::ColonyPanelView, SaveError> to_colony_panel_view(const SaveFile& save,
                                                                             const sim::EconomyRules& rules,
                                                                             std::uint16_t colony, sim::PlayerId viewer,
                                                                             std::string_view name,
                                                                             const sim::ViewOptions& options);

}  // namespace openmoo2::save
