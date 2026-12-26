// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Filling ship designs (#700, #1053, Remake only, docs/design/design-fill.md): which design slots are free and the
// orders that fill them from the build screen; and the rest of the one ship on the design screen. A slot the player has
// ever stored a design in is never free.
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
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
};
// Fills the free slots of the viewer with orders.
DesignFillReport fill_free_designs(Session& session);

// What a ship filled on the design screen may cost: what the player's best colony makes in so many turns.
inline constexpr int kFillTurns = 20;
// The production a turn of the best of these colonies, 0 without one.
[[nodiscard]] int best_production(const sim::ColoniesListView& colonies) noexcept;
// What the player is told about a filled ship, in both languages. `most_cost`: what that colony makes in these turns;
// `price`: what the ship costs now, more than that for a dear hull; `room`: a good part of the hull is still free.
struct FillWords {
    std::string english{};
    std::string german{};
};
[[nodiscard]] FillWords ship_fill_words(const sim::ShipFill& fill, int most_cost, int price, bool room);

}  // namespace openmoo2::app
