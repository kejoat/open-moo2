// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Several people at one computer: ships their owner has scrapped or unloaded in this turn (SaveFile::gone_ships,
// #1617). The Remake shows them to the others until the turn runs, as it does with ships that were sent away (#1185).
// Such an order leaves the record in the ship table and only frees the slot, so the slot and the place are all that is
// noted.
#include <cstddef>
#include <string>
#include <vector>

#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/record_table.hpp"

namespace openmoo2::save {

// Notes in `next` the ships that `command` has used up; `before` = the game as it was before the order.
void note_gone_ships(SaveFile& next, const SaveFile& before, const sim::Command& command);

// The same after loading, from the orders of this turn in the journal of the game. A ship that was between two stars
// has lost its goal then: nobody is shown one. Without a journal (an original save) nothing is known.
void restore_gone_ships(SaveFile& save, const std::vector<std::string>& journal);

// The note about a slot; null when it holds a ship or was free before.
[[nodiscard]] const GoneShip* gone_ship(const SaveFile& save, std::size_t slot);

// Whether the slot counts among sim::GameState::ships: a ship on the map, or one of this turn that is gone. Everybody
// who goes from a number there to a slot, or back, counts with this.
[[nodiscard]] bool counts_on_map(const SaveFile& save, std::size_t slot);

// The record of a slot; one that is gone stands where it was.
[[nodiscard]] Ship shown_ship(const SaveFile& save, std::size_t slot);

// Puts the ships that are gone back into a table made of `save`, except those of `viewer`: he knows his own orders.
void show_gone_ships(const SaveFile& save, sim::RecordTable& ships, int viewer = -1);

}  // namespace openmoo2::save
