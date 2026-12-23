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

namespace openmoo2::save {

// The colony must be a used slot (the callers checked it with to_colony_view).
[[nodiscard]] sim::QueueHead queue_head(const SaveFile& save, const sim::Economy& economy, std::uint16_t colony);

// Name and look of `item`, a queue code or the last completed item of `colony`; no cost and no time.
[[nodiscard]] sim::QueueHead queue_item(const SaveFile& save, std::uint16_t colony, std::int16_t item);

// The planet's place among the star's planets: the occupied orbit slots up to and including its own (1-based).
[[nodiscard]] std::size_t planet_place(const Star& star, std::uint16_t planet) noexcept;

// The colony screen's panel for one colony.
[[nodiscard]] Expected<sim::ColonyPanelView, SaveError> to_colony_panel_view(const SaveFile& save,
                                                                             const sim::EconomyRules& rules,
                                                                             std::uint16_t colony, sim::PlayerId viewer,
                                                                             std::string_view name = "<save>");

}  // namespace openmoo2::save
