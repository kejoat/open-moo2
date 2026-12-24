// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The game menu behind the GAME button, and Continue / Load of the main menu (#236, docs/re/game-menu.md): connects
// the screens of ui/game_menu.hpp with the save games of save_slots.hpp.
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// What the menu needs of the running program; everything may be unset.
struct GameMenuHost {
    std::function<std::pair<int, int>()> volumes{};  // music and effects, percent
    std::function<void(bool effects, int percent, bool released)> set_volume{};
    std::function<ui::Transition()> remake_settings{};  // opens the remake's own settings; unset = Classic
};

// The menu over the galaxy map of the running game. `options` and `session` must outlive the screen. Errors name the
// missing data.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_game_menu(const Options& options,
                                                                                Session& session, GameMenuHost host);

// The load list of the main menu.
// `several`: opened by LOAD in the multi-player set-up, a game of one player is refused with a word where to load it.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_load_list(const Options& options,
                                                                                Session& session, bool several = false);
// Classic: the original's own list behind that button (docs/re/hotseat.md, #586).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_multiplayer_load_list(const Options& options,
                                                                                            Session& session);
// Classic: what LOAD of the set-up says when no slot holds a game for several; empty = the list opens.
[[nodiscard]] std::string no_multiplayer_save(const Session& session);

// Which buttons of the main menu have something to load: Continue needs a game in the auto-save slot, Load any save.
struct MainMenuSaves {
    bool can_continue = false;
    bool can_load = false;
};
[[nodiscard]] MainMenuSaves main_menu_saves(const Session& session);
// Continue: loads the auto-save slot, or the newer save of a closed window (continue_slot).
[[nodiscard]] ui::Transition continue_game(const Options& options, Session& session);

// The player leaves the program from inside a game: the game goes to the auto-save slot first, as in the original. An
// error is shown in a question whether to leave anyway. Nothing is saved without a game or in a headless run without a
// save folder.
[[nodiscard]] ui::Transition leave_program(const Options& options, Session& session);

// The window is closed (#603): the game is saved (write_closing_save). Null = the program ends; else the same question
// as above, which has to be shown. `may_ask`: somebody can answer it. A run by a machine is never asked, nor when the
// system ends the program: then the log says what was lost. `standing`: lives as long as the question.
[[nodiscard]] std::unique_ptr<ui::Screen> close_program(const Options& options, Session& session, bool may_ask,
                                                        std::shared_ptr<void> standing = {});

}  // namespace openmoo2::app
