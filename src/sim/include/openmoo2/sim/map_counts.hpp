// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the map of a campaign counts from its start on (docs/design/campaign.md section 22, issue #1814; Remake only):
// battles, ships and colonies lost, thefts, spies, hungry turns. One small table, filled in one place, count_turn(),
// from what the turn has reported. A game without a campaign has no table; the same reports feed the records of the
// empires (empire_record.hpp).
#include <cstddef>
#include <cstdint>
#include <vector>

namespace openmoo2::sim {

struct TurnState;

// `who`, `whom` and `detail` of a row; -1 = nobody, or not known. A side may be one that is no empire (monsters, ...).
enum class MapCountKind : std::uint8_t {
    battle_won,    // the winner, the beaten side, the star
    battle_drawn,  // the attacker, the defender, the star: nobody has won
    ship_lost,     // whose ship, who has destroyed or taken it, the hull class of a warship
    colony_lost,   // whose colony, who has taken it
    theft,         // the thief, the robbed empire
    spy_lost,      // whose spy
    spy_caught,    // who has caught him
    hungry_turn,   // the empire in which a colony lacked food at this turn end
};
inline constexpr std::size_t kMapCountKinds = 8;

struct MapCount {
    MapCountKind kind = MapCountKind::battle_won;
    int who = -1;
    int whom = -1;
    int detail = -1;
    std::int64_t n = 0;
    friend bool operator==(const MapCount&, const MapCount&) = default;
};

inline constexpr std::size_t kMostMapCounts = 12'000;            // rows; above it a battle forgets its star
inline constexpr std::size_t kSpareMapCounts = 4'000;            // and these are for the rows without one
inline constexpr std::int64_t kHighestMapCount = 1'000'000'000;  // of one row

// The rows, each combination once, in the order of kind, who, whom and detail.
class MapCounts {
public:
    void add(MapCountKind kind, int who, int whom = -1, int detail = -1, std::int64_t n = 1);
    // The sum of the rows with these values; -1 = any. `from` = the lowest `detail` that counts.
    [[nodiscard]] std::int64_t sum(MapCountKind kind, int who, int whom, int detail = -1, int from = -1) const noexcept;
    [[nodiscard]] const std::vector<MapCount>& rows() const noexcept { return rows_; }
    // The next row of a save. False when it is none a table can hold, or not behind the last one.
    [[nodiscard]] bool take(const MapCount& row);
    friend bool operator==(const MapCounts&, const MapCounts&) = default;

private:
    std::vector<MapCount> rows_{};
};

// Source of the turn effects that exist only for these counts and the records of the empires: the values are kind, who,
// whom, detail, the planet of a colony (else -1), and 1 or 0: a ship was lost in a battle or after one. All of them are
// taken at the moment it happens; after the turn an owner or a contact may be another one.
inline constexpr const char* kMapCountEffect = "campaign";

// Adds what the turn has reported, once after every turn: TurnState::effects must be those of this turn alone, and
// TurnState::counts_for_campaign was set before it.
void count_turn(const TurnState& game, MapCounts& counts);

}  // namespace openmoo2::sim
