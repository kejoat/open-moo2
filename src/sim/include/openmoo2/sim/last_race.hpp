// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The custom race a game was started with last (docs/re/new-game.md "Last race"): the race selection offers it again.
// It is kept as a small text file of our own, not in the original's format.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/core/data_language.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/race_rules.hpp"

namespace openmoo2::sim {

struct LastRace {
    std::uint8_t picture = 0;                     // the race whose picture it has, 0..12
    std::array<std::int8_t, kPickBytes> picks{};  // as CustomRace::to_picks
    std::string name{};                           // in the letters of the game's fonts, may be empty
    // In the file: the language of the data whose fonts these are (#2149). Nothing = an older file, or Classic.
    std::optional<DataLanguage> letters{};
    friend bool operator==(const LastRace&, const LastRace&) = default;
};

[[nodiscard]] std::string to_text(const LastRace& race);
// Refuses what no race sheet gives; the error names the line.
[[nodiscard]] Expected<LastRace, std::string> parse_last_race(std::string_view text);

}  // namespace openmoo2::sim
