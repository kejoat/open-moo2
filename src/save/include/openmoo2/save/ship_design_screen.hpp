// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the ship design screen view (docs/re/ship-design-screen.md): the design template of one of the
// viewer's six design slots as the screen opens it. Only reads.
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/ship_design_screen_view.hpp"

namespace openmoo2::save {

// Fails like to_economy_state for a bad table count; a slot outside 0..5 is an error naming the value.
[[nodiscard]] Expected<sim::ShipDesignView, SaveError> to_ship_design_view(const SaveFile& save, sim::PlayerId viewer,
                                                                           int slot, const sim::DesignRules& design,
                                                                           const sim::CombatRules& combat,
                                                                           std::string_view name = "<save>");

}  // namespace openmoo2::save
