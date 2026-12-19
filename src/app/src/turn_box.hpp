// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The star box or fleet panel that is open while the turn ends is open again on the next turn's map, after the reports,
// as in the original (docs/re/galaxy-map.md "With a box open"). The turn builds the map anew, so the session remembers
// what the box showed.
#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// A click or key that a box over the map passes to the map: when it ends the turn the box is remembered.
void keep_turn_box(Session& session, const ui::GalaxyMapScreen& map, const ui::InputEvent& event, const TurnBox& box);

// Opens the remembered box (once), or a stay.
[[nodiscard]] ui::Transition open_turn_box(Session& session, ui::GalaxyMapScreen& map);

// The new map opens it at once when it has nothing else to show first.
void arm_turn_box(Session& session, ui::Screen& map);

}  // namespace openmoo2::app
