// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The one-paragraph description of a premade race under its portrait on the race selection (docs/re/new-game.md "Race
// description lines"): the race's stat picks, then its abilities, then its government. Pure composition; every word
// comes from the player's own text (RaceTexts), the amounts from the rule table.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/race_rules.hpp"

namespace openmoo2::sim {

// The texts from the player's data the sentence is built of.
struct RaceTexts {
    // The label table of the picks screen: [0] unused, [1..9] stat labels, [10..30] ability names (the pick numbers),
    // [31] the name of the poor home.
    std::vector<std::string> labels{};
    std::array<std::string, kGovernments> governments{};
    std::string and_text{};  // the joining word with its spaces, before the government
};

// "<label><amount>" items for the stat picks that are set, ability names for the abilities, joined by ", "; the
// government is added with `and_text` (alone when there is nothing before it). `Halves`: how half a unit of food or of
// money is written. `original` (docs/re/original-bugs.md V173): half a unit less is "0" for food and "1" for money, and
// the poor home is not named; `fixed`: "-1/2", as on the race sheet.
enum class Halves : std::uint8_t { decimal, original, fixed };
[[nodiscard]] std::string describe_race(const std::array<std::int8_t, kPickBytes>& picks, const RaceRules& rules,
                                        const RaceTexts& texts, Halves halves = Halves::decimal);

// An amount as the description prints it: percent or points with a sign ("+25", "-50"); tenths without a trailing ".0"
// ("+1", "-0.5").
[[nodiscard]] std::string format_pick_amount(std::int32_t amount, bool tenths);

}  // namespace openmoo2::sim
