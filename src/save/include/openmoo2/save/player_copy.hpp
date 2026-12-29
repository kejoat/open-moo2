// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The copy of a game for one person (network play step 1, #1567, docs/design/player-copy.md): a game of the same form
// in which everything this person may not know is blank. Every screen reads it like a game. Who may know which field
// stands in src/save/src/player_copy_rules.hpp; a field without a rule does not compile. Only reads the game, draws
// nothing. Nothing uses it yet but the tests: a game at one computer goes on with the whole game.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::save {

// What a window tells him at this moment beyond what he knows (a question of a turn, #2292).
struct ToldNow {
    unsigned empires = 0;                  // a bit for each one it names: he learns its name, race and colour
    std::optional<std::size_t> speaker{};  // the empire that says something: what its text can name comes along
    int message = 0;                       // and what it says, by the number of the text
};

// The copy for the empire `person`, with him at the computer. `view`: the rules of the game that decide which ships he
// sees (sim::view_options_from). `journal`: the orders of the game; the spies another person has sent to him in this
// turn are not told yet (#1521). Fails like to_game_state(), and for an empire the game does not have.
//
// Numbers of records stay as they are, because orders name ships, colonies, planets and stars by them. So a gap tells
// that there are records he does not know, and with the planets, which are numbered star by star, how many bodies an
// unexplored star has (docs/design/player-copy.md); the counts end behind the last record he knows.
[[nodiscard]] Expected<SaveFile, SaveError> copy_for(const SaveFile& game, sim::PlayerId person,
                                                     const sim::ViewOptions& view,
                                                     std::span<const std::string> journal = {},
                                                     std::string_view name = "<copy>", const ToldNow& told = {});

// The same for what stands beside the game: the rules, and his own log, notes, waiting items and exploring ships.
[[nodiscard]] Sidecar copy_sidecar_for(const Sidecar& sidecar, const SaveFile& game, sim::PlayerId person);

// The number that stands in a copy instead of the state of the luck. Screens pick words and tunes with it; it is made
// of the date and the empire alone, so nothing can be counted back from it.
[[nodiscard]] std::uint32_t luck_for_show(std::uint32_t stardate_x10, sim::PlayerId person) noexcept;

}  // namespace openmoo2::save
