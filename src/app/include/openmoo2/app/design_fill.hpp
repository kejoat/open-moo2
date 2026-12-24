// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// One key fills the free ship design slots (#700, Remake only, docs/design/design-fill.md): which slots are free, and
// the orders that fill them. A slot the player has ever stored a design in is never free.
#include <optional>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/design_fill.hpp"

namespace openmoo2::app {

// The free slots of the viewer: empty ones, those this key filled, and in a game started in the Remake those that still
// hold a design of the program. The journal of the game tells: BUILD of the design screen in a slot makes it the
// player's for good. In a game that came from an original save nobody can tell, so its designs count as the player's.
[[nodiscard]] sim::DesignSlots free_design_slots(const Session& session);

// What the key did.
struct DesignFillReport {
    enum class Stop { none, off, game_designs, no_data };
    Stop stop = Stop::none;  // why nothing was tried: the setting, Tactical Combat off, a missing file
    int free = 0;            // slots that were free
    int filled = 0;          // slots that got another design
    bool kept_open = false;  // the slot open on the screen was free, but the player is changing its design
};
// Fills the free slots of the viewer with orders. `open`: the slot whose design the player is changing; it is left out.
DesignFillReport fill_free_designs(Session& session, std::optional<int> open = std::nullopt);

}  // namespace openmoo2::app
