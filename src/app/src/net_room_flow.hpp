// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the person at the computer that decides can do with a network game (#2766, docs/design/network-step-5.md): open
// it, wait in its room until the others are there, begin, and later over the console save, look into the room, play for
// somebody who is gone (S186), go on without an answer, take a seat back (S206) and close the game. Remake only.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/game_to_be.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/net/connection.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// Opens the session's game, just begun or loaded, for people at other computers and gives its room. Whoever sat
// elsewhere in a saved game has that seat again; in any other game the first person sits here and all others elsewhere.
// Session::new_net_game makes the game's end of the lines. The error is a sentence for the player; the session has no
// network game then.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_net_room(Session& session,
                                                                               const std::string& name);
// The room for a new game (#2877): `first` is the choice of the person at this computer. All others choose race, name
// and banner when they have joined, and BEGIN makes the game with them. When this computer cannot listen, the main menu
// says so.
[[nodiscard]] ui::Transition open_room_for_new_game(const Options& options, Session& session,
                                                    const sim::NewGameSettings& settings, const NewGameChoices& first);
// The same for a game that somebody else makes (tests): `next` has two seats and no choice yet.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> gather_in_room(const Options& options,
                                                                                Session& session,
                                                                                std::shared_ptr<GameToBe> next,
                                                                                const NewGameChoices& first);
// The room of the network game that is open here, before it has begun or over the console later.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> net_room_screen(Session& session,
                                                                                 const std::string& name);

// The room as the guest of this program sees it while the people gather (JoinedGame): his own race, settings, leave. It
// goes on to the console by itself when the game begins.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> joined_room_screen(Session& session,
                                                                                    const std::string& name);

// The buttons of the console at this computer: save, room, play for, do not wait. None at any other computer.
enum class ConsoleAction : std::uint8_t { save, room, play_for, do_not_wait };
inline constexpr net::Millis kNoWaitAfter = 30'000;  // so long whoever is asked has at least
[[nodiscard]] std::vector<ui::ConsoleButton> console_buttons(const Session& session);
[[nodiscard]] ui::Transition press_console(Session& session, const std::string& name, ConsoleAction action);
// Puts them on the console; at the computer of a guest the one that leaves the game.
void offer_console_buttons(Session& session, const std::string& name, ui::HandOverScreen& console);

// The room over a console or a turn goes when somebody at this computer has something to do below it.
void room_gives_way(const Session& session, ui::ScreenStack& screens);

// A box of a network game with a title, a text and answers, all in the codes of the fonts; CLOSE and Escape do nothing.
// `choose` as in ui::ChoiceBoxScreen.
[[nodiscard]] ui::Transition net_question(Session& session, std::string title, std::string text,
                                          const std::vector<std::string>& answers,
                                          std::function<ui::Transition(std::size_t)> choose);

}  // namespace openmoo2::app
