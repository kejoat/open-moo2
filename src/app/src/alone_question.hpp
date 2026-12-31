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

// The question as a box: "Go on alone" makes all seats those of this computer and goes on with `then`, the other answer
// leads to the main menu, where the save is as it was. There is no way around it: it has no CLOSE, and Escape does
// nothing. The error says which picture is missing; nothing may be shown then.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> alone_box(Session& session,
                                                                           std::function<ui::Transition()> then);

// The same with the empty console behind it, for a game that has just been loaded.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> alone_console(Session& session,
                                                                               std::function<ui::Transition()> then);

}  // namespace openmoo2::app
