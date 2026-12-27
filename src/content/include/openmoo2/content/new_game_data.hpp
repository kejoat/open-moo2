// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a new game reads from the player's own data files (docs/re/new-game.md "Data"): the pick bytes of the premade
// races (race traits for the galaxy generator), the races' home star names and the ruler name lists. Read at run time,
// never stored; the names are the player's data.
#include <array>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/race_description.hpp"

namespace openmoo2::content {

inline constexpr std::size_t kRulerNamesPerRace = 8;

// The name of star 0, the star with the guardian: the word of the game's title in every language. The original has it
// in the program, no data file holds it alone.
inline constexpr const char* kGuardedStarName = "Orion";

// The new game's tables per premade race.
struct NewGameData {
    std::vector<sim::RaceTraits> traits{};       // per premade race (13)
    std::vector<sim::PickBlock> picks{};         // the 31 pick bytes of each premade race (13)
    std::vector<std::string> home_star_names{};  // STARNAME.LBX entry 0, per race
    std::vector<std::string> ruler_names{};      // RACENAME.LBX records, kRulerNamesPerRace per race
};

// Errors name the archive, the entry and what is wrong.
[[nodiscard]] Expected<NewGameData, std::string> load_new_game_data(DataFiles& data);

// The ship name list the AI's design routine draws from (SHIPNAME.LBX entry 0): 14 races x 48 names, hull class k of
// a race at 8 k + picture mod 8 (kShipNamesPerRace).
inline constexpr std::size_t kShipNamesPerRace = 48;
[[nodiscard]] Expected<std::vector<std::string>, std::string> load_ship_names(DataFiles& data);

// The texts of the race description of the data's language (0 English .. 5 Polish, formats::Language): the label table
// (RACESTUF.LBX entry 8 + language), the government names (entry `language`) and the joining word (message 24 of
// KENTEXT1.LBX).
[[nodiscard]] Expected<sim::RaceTexts, std::string> load_race_texts(DataFiles& data, unsigned language);

// The pick name list of the custom race screen (RACESTUF.LBX entry `language`): 64 strings: group headings with their
// three options (0..35), "governments" (36) and the four governments (37..40), "special abilities" (41) and the 22
// abilities (42..63).
// The archive of the credit roll in the language of the data, the English one when the data lack it.
[[nodiscard]] std::string_view credits_archive(const DataFiles& data);
// The rows of the credit roll (entry 0 of that archive): a table of records of the roll's text; record 0 only counts
// the rows, the others are the left and right text of each row in turn. Empty texts are blank.
[[nodiscard]] Expected<std::vector<std::pair<std::string, std::string>>, std::string> load_credit_rows(DataFiles& data);

// The leader pool of a new game: the 67 records of 59 bytes of the leader file (names, titles, kinds, experience, skill
// masks), which the new game copies into the leader table and then changes (docs/re/new-game-state.md). The file is the
// one of the data's language (language.ini number) as in the original (0x7AAD3): not only the titles differ, the
// HERODATA.LBX of a German install also holds ten leader kinds of an older version. Without the language's file it
// is an error (#541).
inline constexpr std::size_t kLeaderPoolCount = 67;
inline constexpr std::size_t kLeaderPoolRecord = 59;
[[nodiscard]] Expected<std::vector<std::array<std::uint8_t, kLeaderPoolRecord>>, std::string> load_leader_pool(
    DataFiles& data, unsigned language);

inline constexpr std::size_t kPickNameCount = 64;
// The pick name list of the language; an error when it is short.
[[nodiscard]] Expected<std::vector<std::string>, std::string> load_pick_names(DataFiles& data, unsigned language);

}  // namespace openmoo2::content
