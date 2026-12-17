// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the fleet panel's view (docs/re/fleet-panel.md): the ships of fleet icon `icon` of the viewer's
// galaxy view (the same list as `sim::GalaxyView::fleets`), the title names and the lit extra buttons. Only reads.
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/fleet_panel_view.hpp"

namespace openmoo2::save {

// Fails like to_fleets_view; an icon number outside the list is an error too.
[[nodiscard]] Expected<sim::FleetPanelView, SaveError> to_fleet_panel_view(const SaveFile& save, sim::PlayerId viewer,
                                                                           std::size_t icon,
                                                                           std::string_view name = "<save>");

// The panel of the fleet that holds ship `slot` (after an order the remaining ships form a new fleet); nullopt when
// no fleet of the viewer holds it.
[[nodiscard]] Expected<std::optional<sim::FleetPanelView>, SaveError> fleet_panel_of_ship(
    const SaveFile& save, sim::PlayerId viewer, std::uint16_t slot, std::string_view name = "<save>");

}  // namespace openmoo2::save
