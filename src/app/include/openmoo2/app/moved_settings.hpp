// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Personal settings that became rules of a Remake game (#940): so far ship initiative, which changes every tactical
// battle. The original keeps it with the player's settings, and Classic does the same. In the Remake it is chosen
// with the other rules and stands in the save, so a game goes on by its own rules on every computer. A game and a
// player from before keep what they had: each takes the setting over once.
#include <string>
#include <vector>

#include "openmoo2/core/game_options.hpp"
#include "openmoo2/save/sidecar.hpp"

namespace openmoo2::app {

struct Session;

// Whether both sides of a battle act in one turn: the rule of a Remake game, the player's setting in Classic.
[[nodiscard]] bool ship_initiative(const Session& session);
// The switches a turn of the running game starts with: the player's, with ship initiative as the game has it.
[[nodiscard]] GameOptions turn_switches(const Session& session);
// Puts the rule into the options of a game or takes it out.
void set_ship_initiative(save::Sidecar& game, bool on);

// A Remake game was loaded: when it is older than one of these rules, the player's setting becomes the game's. A turn
// that waits in its middle keeps the setting it was started with.
void take_over_settings(Session& session);
// The rules a new Remake game is offered: `rules` with the player's settings that were never offered as rules.
[[nodiscard]] std::vector<std::string> with_moved_settings(const Session& session, std::vector<std::string> rules);

}  // namespace openmoo2::app
