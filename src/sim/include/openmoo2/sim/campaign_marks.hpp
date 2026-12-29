// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a campaign notes beside the records of a game (docs/design/campaign.md section 5, issue #621; Remake only): the
// group a ship belongs to, whether the group is held in its place, and until when a treaty is locked. The notes are
// the marks of the ship and the player table (RecordTable::mark), so they go with the tables wherever a port borrows
// them. A game without a campaign has no marks, and every question here answers "no" at once.
#include <cstdint>

#include "openmoo2/sim/record_table.hpp"

namespace openmoo2::sim {

struct TurnState;

inline constexpr std::uint32_t kShipHeldBit = 0x8000'0000U;
inline constexpr int kLockRow = 16;  // marks of the player table: empire x 16 + other empire

// The mark of a ship of group `group` (0 and up).
[[nodiscard]] constexpr std::uint32_t ship_mark(int group, bool held) noexcept {
    return static_cast<std::uint32_t>(group + 1) | (held ? kShipHeldBit : 0U);
}
// The group of the ship, -1 = none.
[[nodiscard]] inline int ship_group(const RecordTable& ships, int slot) noexcept {
    return static_cast<int>(ships.mark(slot) & ~kShipHeldBit) - 1;
}
// A held ship stays where it is: no order of a computer player moves it, it never flees from a battle, and no rule but
// a lost battle, the event that destroys a ship and the end of its empire takes it away.
[[nodiscard]] inline bool ship_held(const RecordTable& ships, int slot) noexcept {
    return (ships.mark(slot) & kShipHeldBit) != 0;
}

// Whether the treaty (or war) between two empires cannot be changed at this stardate (x 10).
[[nodiscard]] inline bool treaty_locked(const RecordTable& players, int a, int b, std::int64_t stardate) noexcept {
    return a >= 0 && b >= 0 && b < kLockRow && stardate < std::int64_t{players.mark(a * kLockRow + b)};
}
// Locks it for both sides up to the stardate (0 = the lock ends).
inline void lock_treaty(RecordTable& players, int a, int b, std::uint32_t until) {
    players.set_mark(a * kLockRow + b, until);
    players.set_mark(b * kLockRow + a, until);
}

// Takes the marks of ships that are gone, so that the next ship in the slot has none; a ship that a human got (his
// empire took over another one) is not held any more.
void tidy_ship_marks(TurnState& state);

// Whether the ship is under construction or in refit in the yard of the colony: only then its item in the build list
// stands for it.
[[nodiscard]] bool ship_in_yard(const RecordTable& ships, int num_ships, const RecordTable& colonies,
                                const RecordTable& planets, int colony, int ship) noexcept;
// Takes the items out of the build lists whose ship is not in the yard. A campaign's order to take a ship away left
// such an item behind until #2264 and saves hold them; only for games of a campaign. A person's
// list that is empty then makes trade goods. Returns how many there were.
int tidy_ship_orders(TurnState& state);

}  // namespace openmoo2::sim
