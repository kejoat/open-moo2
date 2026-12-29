// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the original's final score screen shows for one empire (docs/re/hall-of-fame.md "Score screen", issue #207):
// the parts of the final score (sim/endgame.hpp) and the pictures rows (people by race, eliminated empires, captured
// colonists). Built from the turn state at the end of the game; no texts (the screens take them from the player's
// data).
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/endgame.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

inline constexpr int kScoreRaces = 14;     // race numbers 0..13 have an icon
inline constexpr int kScoreMaxIcons = 16;  // most icons of the people row and the colonists row

// An empire the player eliminated.
struct ScoreEliminated {
    int empire = 0;
    int race = 0;          // race number of the eliminated empire
    int stamp = 0;         // the stardate word (16 bits unsigned) written when it was eliminated
    std::string leader{};  // its leader's name, the player's own text
};

// Everything the final score screen shows.
struct ScoreView {
    int empire = 0;
    FinalScore parts{};                        // time, total and score with their sign, whatever the rules keep
    int turns = 0;                             // stardate counter minus the start stardate
    int people = 0;                            // inhabitants of the empire's colonies
    int captured_colonists = 0;                // the word of the player record (shown before scaling)
    std::vector<PopSight> people_icons;        // the inhabitant each icon shows, at most kScoreMaxIcons, by race
    std::vector<std::uint8_t> captured_icons;  // race number per golden icon, at most kScoreMaxIcons, ascending
    std::vector<ScoreEliminated> eliminated;
    int race = 0;          // the empire's own race number
    int difficulty = 0;    // the game's difficulty (0 = easiest)
    bool cheated = false;  // the empire's cheat byte: nothing goes into the hall of fame
    int council_part = 0;  // the "won council vote" line is shown only when this is above 0
    std::string leader{};  // the empire's leader name and race name, the player's own text (hall of fame entry)
    std::string race_name{};
};

// How many icons each race gets in the people row: `(n * 160 / people + 5) / 10`, at most 16 in all, races in ascending
// number (docs/re/hall-of-fame.md "Icon rows").
[[nodiscard]] std::array<int, kScoreRaces> score_icon_counts(const std::array<int, kScoreRaces>& by_race, int people);

// The icon rows are drawn by lot from a copy of the game's generator, as the original does, which restores its own
// afterwards: the state is not touched. `fix_icon_rows` (fix.ui.score_icons): inhabitants repeat when a race has fewer
// than its icons (the original then shows an inhabitant of the first colony of the game), and fewer than 16 captured
// colonists keep their races (the original shows race 0 first).
[[nodiscard]] ScoreView make_score_view(const TurnState& state, const EndgameRules& rules,
                                        const std::array<std::uint8_t, 64>& race_costs, int empire,
                                        bool fix_icon_rows = false);

}  // namespace openmoo2::sim
