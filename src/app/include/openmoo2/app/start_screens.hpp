// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the switches of the command line may open or order in a loaded game (#1343, #1510): with a window no more than a
// click could. A run without a window (--headless) is a test and may do everything.
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/options.hpp"

namespace openmoo2::app {

// Why --order, --turns and the switches that open a screen cannot be used now; empty = they can. Several people at one
// computer: nobody has said yet who sits there, so there is nobody whose game may be shown or played.
[[nodiscard]] std::string start_needs_player(const Options& options, const Session& session);

// Why --colony, --report or --audience cannot open what they name; empty = they can. A colony must be the player's own,
// an empire one he has met. The answer is the same for a foreign colony and for a number that is not used.
[[nodiscard]] std::string start_not_shown(const Options& options, const Session& session);

}  // namespace openmoo2::app
