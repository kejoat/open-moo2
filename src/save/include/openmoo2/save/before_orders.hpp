// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Several people at one computer: what an order changes at once and the others must not see before the turn runs
// (SaveFile::before_orders, #1617). First ships that are off the map: scrapped, unloaded, sent to be refitted. The
// Remake shows them to the others until the turn runs, as it does with ships that were sent away (#1185). The whole
// record is kept as it was before the order, for a refit changes it, and a new ship put into a build list takes the
// record of a scrapped one at once. Then the colonies: a sold building, and colonists who were sent away.
// tests/app/orders_seen_test.cpp goes through every order.
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::save {

// Notes in `next` the ships of the player that `command` took off the map, and what it changed on his colonies;
// `before` = the game as it was before the order. A ship that founded a colony or an outpost is not noted: the colony
// is there for everybody at once.
void note_before_orders(SaveFile& next, const SaveFile& before, const sim::Command& command);

// The Remake only, after note_before_orders. A sold building that slows other empires' ships near its star (45) keeps
// doing so until the turn runs, else the next person's own fleets would tell of the sale (#2099): the owner's bit in
// the star's mask stays, and the turns of the others' ships stay as before the order; sim::release_held_interdiction
// lets it take effect. The seller still reads the new turns at once. And the other way round (#2114): an order that
// changes the turns of the own ships under way (an officer dismissed or moved) counts at once, the others read the old
// ones, also when the ship leaves the map afterwards. Of two such orders about one ship the owner's counts: somebody
// who then sells that building reads the old turns until the turn runs, for the new ones would tell of the other order.
// `state`: the game right after the order, with its nebulae; the ships that are gone for their owner are counted in a
// copy of it, for the seller still sees them fly.
void hold_back_orders(SaveFile& next, const SaveFile& before, const sim::Command& command, const sim::TurnState& state,
                      const sim::TurnRules& rules);

// The turns left of the ship in `slot` as `viewer` reads them.
[[nodiscard]] std::uint8_t shown_turns(const SaveFile& save, std::size_t slot, int viewer);

// The game with those turns in its ship table, for the views that are made from it: `save` itself where nothing is held
// for this viewer, else a copy in `copy`. It lives as long as both.
[[nodiscard]] const SaveFile& with_held_turns(const SaveFile& save, int viewer, std::optional<SaveFile>& copy);

// The planet type of the colony of a slot as `viewer` sees it: a shield sold in this turn still holds.
[[nodiscard]] std::uint8_t shown_planet_type(const SaveFile& save, std::size_t slot, sim::PlayerId viewer,
                                             const sim::ViewOptions& options);

// The notes as lines of a Remake save (section `gone`, docs/design/remake-save.md), and back. A line of another date (a
// program that does not know the section keeps it) or one that does not fit the game is left out. `tell`: with a
// warning in the log.
[[nodiscard]] std::vector<std::string> before_orders_lines(const SaveFile& save);
void read_before_orders(SaveFile& save, const std::vector<std::string>& lines, bool tell = true);

// The note about a slot; null when a ship on the map stands in it.
[[nodiscard]] const GoneShip* gone_ship(const SaveFile& save, std::size_t slot);

// Whether the slot counts among sim::GameState::ships: a ship on the map, or one of this turn that is gone. Everybody
// who goes from a number there to a slot, or back, counts with this.
[[nodiscard]] bool counts_on_map(const SaveFile& save, std::size_t slot);

// The ship of a slot as the others see it: the noted one before the one in the table. It lives as long as `save`.
[[nodiscard]] const Ship& shown_ship(const SaveFile& save, std::size_t slot);

// Puts the ships that are gone back into a table made of `save`, except those of `viewer`: he knows his own orders.
void show_gone_ships(const SaveFile& save, sim::RecordTable& ships, int viewer = -1);

// Puts the bases sold in this turn back into the masks of a table of stars made of `save`: without them ships under way
// take no orders any more, and then the others would be shown their goal (sim::Ship::open_goal).
void show_sold_bases(const SaveFile& save, sim::RecordTable& stars);

// The note about a colony; null = there is none.
[[nodiscard]] const ColonyBefore* colony_before(const SaveFile& save, std::size_t slot);

// How many people live in the colony of a slot as `viewer` sees it.
[[nodiscard]] std::uint8_t shown_population(const SaveFile& save, std::size_t slot, sim::PlayerId viewer,
                                            const sim::ViewOptions& options);

// The state for what the program works out for `viewer` about colonies, also of others: with hidden orders those have
// their people and buildings from before them. Whoever shows a number about somebody else's colony takes this, not
// to_economy_state (#1765).
[[nodiscard]] Expected<sim::EconomyState, SaveError> to_economy_state_for(const SaveFile& save, sim::PlayerId viewer,
                                                                          const sim::ViewOptions& options,
                                                                          std::string_view name);

// The game as `viewer` sees the others in it: their ships that are gone, their people and their sold buildings in their
// places. It has no notes.
[[nodiscard]] SaveFile as_seen_by(SaveFile save, int viewer);

}  // namespace openmoo2::save
