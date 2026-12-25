// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Find by name (#298) and the player's own notes on the map (#304), docs/design/find-and-notes.md: what this player
// knows becomes the list of the find window; the notes are drawn over the map and in the star's box. Remake only. No
// command, no draw, nothing of the original's save.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/map_notes.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/find_screen.hpp"
#include "openmoo2/ui/note_screens.hpp"

namespace openmoo2::ui {
class GalaxyMapScreen;
class StarSystemPopup;
}  // namespace openmoo2::ui

namespace openmoo2::app {

// The notes of the human at the computer; null with the switch off (Classic) or while nobody has sat down.
[[nodiscard]] MapNotes* own_notes(Session& session);

// The lines of the Remake save (`@<empire>`, then its notes) and the notes read from the loaded sidecar.
[[nodiscard]] std::vector<std::string> note_lines(const Session& session);
void restore_map_notes(Session& session);

// Everything the viewer can find: stars whose name he knows, his colonies, the fleets he sees and his leaders.
[[nodiscard]] std::vector<ui::FindEntry> find_entries(Session& session);

// Shows the place of `event` on the map (the check of the message log first) and opens what stands for it there.
[[nodiscard]] ui::Transition jump_to_place(Session& session, ui::GalaxyMapScreen& map, const TurnEvent& target);

// The windows of the search, of the note list and of one star's note (#304).
[[nodiscard]] ui::Transition open_find(Session& session, ui::GalaxyMapScreen& map);
[[nodiscard]] ui::Transition open_notes(Session& session, ui::GalaxyMapScreen& map);
[[nodiscard]] ui::Transition open_note_editor(Session& session, std::uint16_t star);

// Draws the marks of the notes over every map built from now on.
void decorate_map(Session& session, ui::GalaxyMapScreen& map);
// The strip with the star's note at its box.
void add_note_footer(Session& session, ui::StarSystemPopup& popup, std::uint16_t star);

}  // namespace openmoo2::app
