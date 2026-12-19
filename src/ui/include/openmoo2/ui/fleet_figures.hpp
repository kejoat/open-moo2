// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The overlay "speed and cost" of the fleets screen (#170, docs/design/overlays.md): drawn over the finished picture.
#include <string>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// One line under the ships of an own fleet: speed, range and command points of the selected ships, or of all when none
// is selected.
[[nodiscard]] std::string fleet_figures_text(const sim::FleetFigures& figures, Language language);
void draw_fleet_figures(Surface& surface, const render::FontSet& fonts, const sim::FleetsView& view,
                        const FleetsState& state, Language language, const FleetsLayout& layout = {});

}  // namespace openmoo2::ui
