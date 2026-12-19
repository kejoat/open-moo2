// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Turns that follow each other by themselves while nothing happens (the settings' switch "wait at the end of a turn"
// off, #259; docs/re/game-menu.md "Turns without waiting").
#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// The state after a turn lets the next one follow: nothing noteworthy happened to the viewer's empire, and no fleet of
// others is seen at a star with a colony of the viewer or on its way to one.
[[nodiscard]] bool quiet_turn(const Session& session, const sim::GalaxyView& map);

// Called for the map after a turn, once its own prompts are armed: with the switch off, no prompt and a quiet turn the
// map shows the note with the stardate and presses TURN again.
void arm_next_turn(Session& session, ui::Screen& map);

}  // namespace openmoo2::app
