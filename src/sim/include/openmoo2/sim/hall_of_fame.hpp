// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The hall of fame of the end of the game (docs/re/hall-of-fame.md, issue #207): ten entries kept in the original's
// file `HOF.M2` (452 bytes), the insertion of a final score, and the two messages the original shows after a game.
// Pure data and rules, no I/O. The names are the player's own (leader and race text of the game), never ours.
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kHallEntries = 10;
inline constexpr std::size_t kHallNameBytes = 20;  // a name field with its end byte
inline constexpr std::size_t kHallFileBytes = 452;
inline constexpr std::int16_t kHallMarker = 0x82;  // first word of a valid file

// One line of the list.
struct HallEntry {
    std::string leader{};    // at most 19 characters
    std::int16_t score = 0;  // the score word (16 bits like every part of the final score)
    std::int16_t race = 0;   // race number
    std::uint8_t difficulty = 0;
    std::string race_name{};  // at most 19 characters
    friend bool operator==(const HallEntry&, const HallEntry&) = default;
};

// Which message the original shows after an entry: the score beats every entry of the table (the "best" text,
// H string 39), it does not (H string 40), or the empire used a cheat code and is refused its place (H string 23).
enum class HallMessage : std::uint8_t { none, best, good, cheated };

// The list of the ten best scores and its file form.
class HallOfFame {
public:
    // Entries in rank order, lowest score first (the order the original keeps in memory after loading).
    std::array<HallEntry, kHallEntries> entries{};

    // The original's file: marker word, ten leader names (20 bytes each), ten score words, ten race words, ten
    // difficulty bytes, ten race names (20 bytes each). A file that is not 452 bytes or lacks the marker is an error
    // (the original then fills the table with default entries instead).
    [[nodiscard]] static Expected<HallOfFame, std::string> parse(std::span<const std::uint8_t> file);
    [[nodiscard]] std::vector<std::uint8_t> serialize() const;

    // The table the original makes when there is no file (0x9F540, docs/re/hall-of-fame.md section 4): 56 draws of the
    // game's generator for the races, the names and the scores. Leaders: the original has ten names in its program,
    // which are not copied; `leaders` are names of the player's data, kLeadersPerRace for each of the 13 races.
    // The highest score comes first: only a load sorts, so the first score entered drops the best default one.
    static constexpr std::size_t kLeadersPerRace = 8;
    [[nodiscard]] static HallOfFame defaults(Rng& rng, std::span<const std::string> race_names,
                                             std::span<const std::string> leaders);

    // The original's load step: the entries are put into ascending score order (stable for ties, hypothesis: the
    // original sorts with the C library's sort whose tie order is not known).
    void normalise();

    // The rule of the score screen routine: the entry that is the last (highest) one whose score is at most `score`
    // is replaced after shifting every lower entry down by one place; a score below every entry changes nothing. The
    // table is in rank order afterwards.
    // Returns the message to show and whether the table changed. `cheated` = the empire's cheat byte: nothing is
    // entered, and a score that would have had a place gets the message about it.
    struct Outcome {
        bool inserted = false;
        HallMessage message = HallMessage::none;
        std::size_t place = 0;  // index into `entries` after the insertion (valid when inserted)
    };
    [[nodiscard]] Outcome insert(const HallEntry& entry, bool cheated = false);

    // The highest score in the list.
    [[nodiscard]] std::int16_t best_score() const;
};

}  // namespace openmoo2::sim
