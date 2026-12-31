// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the ship design screen goes by (ship_design_flow.cpp).
#include <memory>

#include "openmoo2/app/app.hpp"

namespace openmoo2::app {

// The rules of the game for the design screen. Classic shows the original's own price of a refit, also in a game of the
// Remake that has the queue's price switched on: that is a matter of the display, the order charges the same. The
// Remake's screen counts the traits of the player's race in its numbers (#2313).
[[nodiscard]] std::shared_ptr<const sim::TurnRules> design_screen_rules(const Session& session);

}  // namespace openmoo2::app
