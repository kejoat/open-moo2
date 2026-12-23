// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the ship design screen (docs/re/ship-design-screen.md): the design template of one of the
// viewer's design slots, or of a ship to refit, as the screen opens it. Only reads.
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/sim/ship_design_screen_view.hpp"

namespace openmoo2::save {

// Fails like to_economy_state for a bad table count; a slot outside 0..5 is an error naming the value.
[[nodiscard]] Expected<sim::ShipDesignView, SaveError> to_ship_design_view(const SaveFile& save, sim::PlayerId viewer,
                                                                           int slot, const sim::DesignRules& design,
                                                                           const sim::CombatRules& combat,
                                                                           std::string_view name = "<save>");

// The working copy of the screen (#246) for a design slot 0..4, or for the ship record `ship` of the viewer (a refit).
// The rules and the ship name list of the player's data must outlive it.
[[nodiscard]] Expected<sim::DesignEditor, SaveError> to_design_editor(const SaveFile& save, sim::PlayerId viewer,
                                                                      int slot, const sim::DesignRules& design,
                                                                      const sim::CombatRules& combat,
                                                                      const std::vector<std::string>& ship_names,
                                                                      std::string_view name = "<save>");
// An editor that starts from an existing ship.
[[nodiscard]] Expected<sim::DesignEditor, SaveError> to_refit_editor(const SaveFile& save, sim::PlayerId viewer,
                                                                     int ship, const sim::DesignRules& design,
                                                                     const sim::CombatRules& combat,
                                                                     const std::vector<std::string>& ship_names,
                                                                     std::string_view name = "<save>");

}  // namespace openmoo2::save
