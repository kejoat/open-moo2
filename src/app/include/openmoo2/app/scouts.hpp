// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Ships that explore by themselves (#301, docs/design/scouts.md). Remake only (comfort `scouts`). Every order is a
// normal MoveShips command of the player, checked by the simulation and written to the journal.
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/fleet_panel.hpp"

namespace openmoo2::app {

// What a change of the order or a pass of the scouts did.
struct ScoutReport {
    int started = 0;  // ships that now explore by themselves
    int stopped = 0;  // ships whose order was taken back
    int sent = 0;     // move orders given
    int done = 0;     // ships that found nothing left to explore; they explore no more
    int guarded = 0;  // dangerous stars that were left out for one of those
    int going = 0;    // after the key: ships of the choice that do explore now, beside those that found nothing
};

// Whether the ship explores by itself.
[[nodiscard]] bool is_scout(const Session& session, std::uint16_t ship) noexcept;
// The explore key and button for the marked ships: warships only; when every one of them explores already, the order
// is taken back, otherwise all of them explore and those that wait at a star leave at once.
ScoutReport toggle_scouts(Session& session, const std::vector<std::uint16_t>& ships);
// Ships that are gone or in other hands (the slot may hold another one by now) explore no more, of every empire and
// also with the comfort off.
void forget_lost_scouts(Session& session);
// The start of a turn of the viewer: every exploring ship that waits at a star gets its next order.
ScoutReport run_scouts(Session& session);
// An order given by hand ends the exploring of its ships (called for every command that was applied).
void scouts_ordered(Session& session, const sim::Command& command);
// The words for a report, in the session's language; empty when there is nothing to tell.
[[nodiscard]] std::string scout_words(const Session& session, const ScoutReport& report);

// A pass at the start of a turn: ships with nothing left to explore are named in a box of the turn's reports.
void tell_scouts(Session& session, const ScoutReport& report);

// The fleet panel's part: a mark on every exploring ship and a strip with their number and a button to end it.
void add_panel_extras(Session& session, ui::FleetPanelHooks& hooks);

// The lines of the Remake save and back; lines that are not understood are skipped.
[[nodiscard]] std::vector<std::string> scout_lines(const Session& session);
void restore_scouts(Session& session);

}  // namespace openmoo2::app
