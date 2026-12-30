// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a game of the Remake notes about each person's empire for the two own pages of the information screen (#2416,
// docs/design/empire-record.md): six numbers at every turn end, and counters of colonies, ships and battles. It reads
// the game after a turn and changes nothing in it; no rule asks for it.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

struct TurnState;

// The numbers of one empire after a turn, as the galaxy map shows them.
struct TurnNumbers {
    std::int32_t turn = 0;  // the stardate x 10 minus the first one: 0 = the start of a game
    std::int32_t income = 0;
    std::int32_t production = 0;
    std::int32_t research = 0;
    std::int32_t food = 0;  // left over; below 0 = missing
    std::int32_t population = 0;
    std::int32_t command_used = 0;
    std::int32_t command_points = 0;
    friend bool operator==(const TurnNumbers&, const TurnNumbers&) = default;
};
inline constexpr std::size_t kTurnValues = 7;  // of a line, behind the turn

// Whom a row of the wars is about: an empire by its number, or one of these.
inline constexpr int kFoeMonsters = 100;
inline constexpr int kFoeInvaders = 101;
inline constexpr int kFoeUnknown = 102;  // nobody, or an attacker the empire was never told of

struct WarRow {
    int foe = kFoeUnknown;
    std::int32_t won = 0;    // battles
    std::int32_t lost = 0;   // battles
    std::int32_t drawn = 0;  // battles that nobody won
    std::int32_t destroyed = 0;
    std::int32_t ships_lost = 0;
    friend bool operator==(const WarRow&, const WarRow&) = default;
};

struct EmpireRecord {
    std::optional<std::int32_t> since{};  // the turn the counting began with; none = nothing noted yet
    std::vector<TurnNumbers> turns{};     // rising; a turn an older program played is missing
    // Colonies and outposts.
    std::int32_t founded = 0;  // also natives that joined and systems given to the empire
    std::int32_t conquered = 0;
    std::int32_t colonies_lost = 0;
    std::int32_t ships_built = 0;
    std::int32_t ships_scrapped = 0;
    std::vector<WarRow> wars{};            // by `foe`, each once
    std::vector<std::uint16_t> planets{};  // those the empire held when it was noted last, rising

    // False in a copy at another computer, which does not have them (is_planets_line). An empire without any colony has
    // none, too, but knows it.
    bool has_planets = false;

    [[nodiscard]] bool empty() const noexcept { return !since; }
    friend bool operator==(const EmpireRecord&, const EmpireRecord&) = default;
};
using EmpireRecords = PerEmpire<EmpireRecord>;

inline constexpr std::size_t kMostRecordTurns = 2000;                // of one empire; the oldest go
inline constexpr std::int32_t kHighestRecordNumber = 1'000'000'000;  // of any number in it

// The six numbers now.
[[nodiscard]] TurnNumbers turn_numbers(const TurnState& game, int empire);
// Before a turn that is noted: the numbers and the planets a new record begins with. One that has begun stays as it is,
// but for its planets when turns are missing since the last one noted (an older program played them).
// `settled`: planets the empire has settled by order since the turn began; it did not have them before.
void begin_record(EmpireRecord& record, const TurnState& game, int empire, std::span<const std::uint16_t> settled = {});
// After a turn, once: TurnState::effects are those of this turn, and counts_for_campaign was set before it. `scrapped`:
// ships the empire has scrapped by order since the last call. For a record that has not begun: nothing.
void note_turn(EmpireRecord& record, const TurnState& game, int empire, int scrapped);

// The lines of the save (section `stat`), printable ASCII: per empire with a record `@<empire>`, `since`, the turns,
// the counters, the wars, the planets.
[[nodiscard]] std::vector<std::string> record_lines(const EmpireRecords& records);
// Lines that are none of these are left out; `skipped` counts them.
[[nodiscard]] EmpireRecords records_from_lines(std::span<const std::string> lines, std::size_t* skipped = nullptr);
// The same lines without what only the computer that decides may know: the numbers of the planets.
[[nodiscard]] bool is_planets_line(const std::string& line) noexcept;

}  // namespace openmoo2::sim
