// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What every list of saves does with the save the player has chosen, and how it draws one (game_menu.cpp).
#include <functional>
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/deleted_saves.hpp"
#include "openmoo2/app/save_shelf.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/load_screen.hpp"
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

// "2 people", in the codes of the fonts: what stands for a game of several people where no name of one may stand
// (#572).
[[nodiscard]] std::string people_text(const Session& session, const ReadSave& save);
// A box with one sentence over a list of saves; the text in the codes of the game's fonts.
[[nodiscard]] ui::Transition save_notice(Session& session, std::string text);
// The question whether the save on a line shall go. `slot`: the one it stands in, 0 = none; `another`: that has a
// second file, which stays. `art` null = a test.
[[nodiscard]] ui::Transition ask_about_save(Session& session, const std::shared_ptr<const ui::LoadArt>& art,
                                            const ui::LoadLine& line, int slot, bool another,
                                            std::function<ui::Transition()> yes);
// Where deleted saves go, and why nothing was deleted: sentences for the player, UTF-8.
[[nodiscard]] std::string where_deleted_text(const Session& session, std::size_t files);
[[nodiscard]] std::string not_deleted_text(const Session& session, const Deletion& deletion);

// The box after a save that failed (`err`, for the log): what is wrong, or the question whether to write over a game
// that cannot be kept. `after`: what follows when he has said yes and it worked.
[[nodiscard]] ui::Transition save_failed(Session& session, int number, const std::string& name, const std::string& err,
                                         const std::function<ui::Transition()>& after);

// From a list of the menus into the game: the picture fades out and the map fades in; a message about a failure does
// not.
[[nodiscard]] ui::Transition into_game(ui::Transition t);

}  // namespace openmoo2::app
