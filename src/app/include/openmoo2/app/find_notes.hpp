// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Find by name (#298), docs/design/find-and-notes.md: what this player knows becomes the list of the find window.
// Remake only. No command, no draw, nothing of the original's save.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/find_screen.hpp"

namespace openmoo2::ui {
class GalaxyMapScreen;
}  // namespace openmoo2::ui

namespace openmoo2::app {

// Everything the viewer can find: stars whose name he knows, his colonies, the fleets he sees and his leaders.
[[nodiscard]] std::vector<ui::FindEntry> find_entries(Session& session);

// Shows the place of `event` on the map (the check of the message log first) and opens what stands for it there.
[[nodiscard]] ui::Transition jump_to_place(Session& session, ui::GalaxyMapScreen& map, const TurnEvent& event);

[[nodiscard]] ui::Transition open_find(Session& session, ui::GalaxyMapScreen& map);

}  // namespace openmoo2::app
