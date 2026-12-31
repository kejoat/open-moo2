// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A game that was played with people at other computers is opened without them (S204, #2766): before anything of it is
// shown the player is asked whether he goes on alone, which means that he plays their empires and sees them. Remake
// only.
#include <functional>
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// Whether seats of living people belong to other computers, and no network game is open in which they could come back.
// As long as it is true nobody sits down here for them, and no window of theirs opens.
[[nodiscard]] bool others_missing(const Session& session);

// Out of the running game without a save: nothing of it stays in the session but what the program has to say.
[[nodiscard]] ui::Transition to_main_menu(Session& session);

// The question as a box over the empty console: "Go on alone" makes all seats those of this computer and goes on with
// `then`, the other answer leads to the main menu, where the save is as it was. There is no way around it. Until it is
// answered the session holds no game: the question has it, so whatever the program can do meanwhile finds none (the
// replay, a menu, a key, a start option, a save). The error says which picture is missing; the game is still in the
// session then, and nothing of it may be shown.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> alone_console(Session& session,
                                                                               std::function<ui::Transition()> then);

}  // namespace openmoo2::app
