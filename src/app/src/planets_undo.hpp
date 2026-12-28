// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The click on a ship icon of the planets list (docs/re/planets-list.md "Undoing an order"): after a question the
// ship goes back to its star, or to the nearest own one when it is between two stars, and its colonise order ends.
#include <cstdint>
#include <optional>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/planets_list_view.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// The star the ship is sent to: the one it stands at, else the own, not blockaded star with the shortest trip, else
// the capital's star; nothing when the viewer has no capital either.
[[nodiscard]] std::optional<std::uint16_t> undo_star(const Session& session, const sim::PlanetsListShip& ship);

// Classic: a box over the planets list opens, and the original's table of mouse fields may hide one of its keys
// (#2039, docs/re/planets-list.md "Escape and the notices over the list").
void planets_box_opens(Session& session, ui::NoticeBoxScreen& box);
void planets_box_opens(Session& session, ui::ConfirmBoxScreen& box);

// Asks whether to take the colonise order back, then moves the ship.
[[nodiscard]] ui::Transition undo_send_flow(Session& session, const sim::PlanetsListShip& ship,
                                            const sim::PlanetsListPlanet& planet);

}  // namespace openmoo2::app
