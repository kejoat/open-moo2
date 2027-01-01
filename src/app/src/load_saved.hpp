// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What every list of saves does with the save the player has chosen, and how it draws one (game_menu.cpp).
#include <functional>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// A save as a list draws it: name, star date, time; the texts in the codes of the game's fonts.
[[nodiscard]] ui::SaveRow save_row(const Session& session, const SaveSlot& slot);
// Takes letters off the end of a row's name until it fits the width of a name the player may type.
void cut_to_row(const Session& session, std::string& name);

// The Remake: the running game is saved first (#1605), then the chosen one takes its place; what cannot be loaded gets
// a box that says why. `own`: one of the ten slots, which becomes the one used last. `several`: from the list for
// several people.
[[nodiscard]] ui::Transition load_chosen(const Options& options, Session& session, const SaveSlot& slot, bool own,
                                         bool several);

// A box with one sentence over a list of saves; the text in the codes of the game's fonts.
[[nodiscard]] ui::Transition save_notice(Session& session, std::string text);
// The question before something of the player goes: NO is marked, and Enter alone is none. Nothing happens when the box
// cannot be shown.
[[nodiscard]] ui::Transition ask_before_deleting(Session& session, std::string text,
                                                 std::function<ui::Transition()> yes);

// From a list of the menus into the game: the picture fades out and the map fades in; a message about a failure does
// not.
[[nodiscard]] ui::Transition into_game(ui::Transition t);

}  // namespace openmoo2::app
