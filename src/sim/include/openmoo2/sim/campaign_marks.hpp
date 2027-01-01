// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a campaign notes beside the records of a game (docs/design/campaign.md section 5, issue #621; Remake only): the
// group a ship belongs to, whether the group is held in its place, until when a treaty is locked, and which
// technologies an empire cannot get (#2502). The notes are
// the marks of the ship and the player table (RecordTable::mark), so they go with the tables wherever a port borrows
// them. A game without a campaign has no marks, and every question here answers "no" at once.
#include <cstdint>

#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/research_rules.hpp"

namespace openmoo2::sim {

struct TurnState;

inline constexpr std::uint32_t kShipHeldBit = 0x8000'0000U;
// The ship came along from an earlier map: it keeps a better drive than its empire has, with and without a group
// (#2885).
inline constexpr std::uint32_t kShipBroughtBit = 0x4000'0000U;
inline constexpr std::uint32_t kShipBits = kShipHeldBit | kShipBroughtBit;  // what is not the group in the mark
inline constexpr int kLockRow = 16;  // marks of the player table: empire x 16 + other empire

// The mark of a ship of group `group` (0 and up).
[[nodiscard]] constexpr std::uint32_t ship_mark(int group, bool held) noexcept {
    return static_cast<std::uint32_t>(group + 1) | (held ? kShipHeldBit : 0U);
}
// The group of the ship, -1 = none.
[[nodiscard]] inline int ship_group(const RecordTable& ships, int slot) noexcept {
    return static_cast<int>(ships.mark(slot) & ~kShipBits) - 1;
}
[[nodiscard]] inline bool ship_brought(const RecordTable& ships, int slot) noexcept {
    return (ships.mark(slot) & kShipBroughtBit) != 0;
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

// ---- research (#2502) ----
// Behind the treaties 16 marks for each empire: a bit for each technology that is locked, a bit for each of them that
// was on offer before, and one mark that says that something was noted at all.
inline constexpr int kResearchMarks = kLockRow * kLockRow, kResearchMarkRow = 16, kTechnologyWords = 7,
                     kResearchNoted = 2 * kTechnologyWords;
static_assert(kTechnologyWords * 32 >= kResearchApps && kResearchNoted < kResearchMarkRow);
[[nodiscard]] constexpr int research_mark(int empire, int word) noexcept {
    return kResearchMarks + empire * kResearchMarkRow + word;
}
// Whether a campaign has changed what the empire can research: only then its fields are no plain chain any more.
[[nodiscard]] inline bool research_noted(const RecordTable& players, int empire) noexcept {
    return empire >= 0 && empire < kLockRow && players.mark(research_mark(empire, kResearchNoted)) != 0;
}
// Whether the empire can neither research the technology nor get it from anybody.
[[nodiscard]] inline bool technology_locked(const RecordTable& players, int empire, int app) noexcept {
    return app > 0 && app < kResearchApps && research_noted(players, empire) &&
           (players.mark(research_mark(empire, app / 32)) >> (app % 32) & 1U) != 0;
}

// ---- leaders who wait in the bag (#2488) ----
// Behind those of the research: a bit for each leader who served the empire that is watched and was let go. His record
// does not tell it, for he is as free as one who never came. Watched is the human, while somebody waits in his bag.
inline constexpr int kServiceMarks = kResearchMarks + kLockRow * kResearchMarkRow, kLeaderWords = 3;
// The Guardian's officer came from the bag (1, rebuilt on load) or from the story (2, saved).
inline constexpr int kHiredMarks = kServiceMarks + kLeaderWords + 1, kGuardianAlong = kHiredMarks + kLeaderWords;
inline constexpr std::uint32_t kGuardianGift = 2;
// Reserved for the story on this map, for every empire (#2543).
inline constexpr int kReservedMarks = kGuardianAlong + 1;
// The other candidate owes the human a declaration after a refused election (#2326). One entry per
// candidate, holding the human's empire plus one. The refit marks that follow have their own save lines.
inline constexpr int kCouncilWars = kReservedMarks + kLeaderWords;
inline void owe_council_war(RecordTable& players, int candidate, int human) {
    players.set_mark(kCouncilWars + candidate, static_cast<std::uint32_t>(human + 1));
}
// Whose ships can come along (the empire + 1, 0 = nobody's; rebuilt on load), and for each of them in the yard the
// design it had before the refit: an unfinished one does not count on the next map.
inline constexpr int kWatchRefits = kCouncilWars + kLockRow, kRefitWords = 25;
inline constexpr int refit_mark(int slot) {
    return kWatchRefits + 1 + slot * kRefitWords;
}
inline void remember_refit(RecordTable& players, const RecordTable& ships, int slot) {
    constexpr int kOwner = 0x63, kMode = 0x64, kInRefit = 4;
    const std::uint32_t watched = players.mark(kWatchRefits);
    if (watched == 0 || static_cast<std::uint32_t>(ships.u8(slot, kOwner)) + 1U != watched ||
        ships.u8(slot, kMode) == kInRefit) {
        return;
    }
    // The last word holds only three bytes of the design; its highest byte says that something is noted.
    for (int i = 0; i < kRefitWords; ++i) {
        const auto word = ships.u32(slot, 4 * i);
        players.set_mark(refit_mark(slot) + i, i == kRefitWords - 1 ? (word & 0xFFFFFFU) | 0x1000000U : word);
    }
}
[[nodiscard]] inline bool leader_reserved(const RecordTable& players, int leader) noexcept {
    return leader >= 0 && leader < kLeaderWords * 32 &&
           (players.mark(kReservedMarks + leader / 32) >> (leader % 32) & 1U) != 0;
}
inline void reserve_leader(RecordTable& players, int leader, bool hold) {
    if (leader >= 0 && leader < kLeaderWords * 32) {
        const int word = kReservedMarks + leader / 32;
        const auto bit = std::uint32_t{1} << (leader % 32);
        players.set_mark(word, hold ? players.mark(word) | bit : players.mark(word) & ~bit);
    }
}

inline void watch_service(RecordTable& players, int empire) {
    players.set_mark(kServiceMarks + kLeaderWords, static_cast<std::uint32_t>(empire + 1));
}
inline void note_service(RecordTable& players, int empire, int leader, int first) {
    if (empire >= 0 && leader >= 0 && leader < kLeaderWords * 32 &&
        players.mark(kServiceMarks + kLeaderWords) == static_cast<std::uint32_t>(empire + 1)) {
        const int word = first + leader / 32;
        players.set_mark(word, players.mark(word) | (std::uint32_t{1} << (leader % 32)));
    }
}
inline void note_hired(RecordTable& players, int empire, int leader) {
    note_service(players, empire, leader, kHiredMarks);
}
inline void note_let_go(RecordTable& players, int empire, int leader) {
    note_service(players, empire, leader, kServiceMarks);
}
[[nodiscard]] inline bool was_hired(const RecordTable& players, int leader) noexcept {
    return leader >= 0 && leader < kLeaderWords * 32 &&
           (players.mark(kHiredMarks + leader / 32) >> (leader % 32) & 1U) != 0;
}
[[nodiscard]] inline bool was_let_go(const RecordTable& players, int leader) noexcept {
    return leader >= 0 && leader < kLeaderWords * 32 &&
           (players.mark(kServiceMarks + leader / 32) >> (leader % 32) & 1U) != 0;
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
