// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of the galactic council and the end of the game, built from data/rules/<set>/council.rules and
// endgame.rules (docs/re/council.md, docs/tools/rule-tables.md). Plain data, no I/O.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

// Numbers of the galactic council (council.*).
struct CouncilRules {
    std::int32_t start_stardate = 0;
    std::int32_t first_turn = 0;
    std::int32_t interval = 0;
    std::int32_t min_empires = 0;
    std::int32_t vote_roll = 0;
    std::int32_t war_score = 0;
    std::int32_t ally_score = 0;
    std::int32_t like_plus = 0;
    std::int32_t dislike_minus = 0;
    std::int32_t abstain_event = 0;
    std::int32_t event_for = 0;
    std::int32_t event_against = 0;
    std::int32_t vote_divisor = 0;
    std::int32_t need_mul = 0;
    std::int32_t need_add = 0;
    std::int32_t need_div = 0;
    std::int32_t opinion_weight = 0;
    std::int32_t word_weight = 0;
    std::int32_t war_with_other_bonus = 0;
    std::int32_t orion_bonus = 0;
    // opt.galaxy.no_orion (set per game, not read from files, #197): the galaxy has no Orion system, so star 0 is an
    // ordinary star and its planets never give the Orion bonus.
    bool no_orion = false;
    // opt.council.as_early_as_usual (set per game, #1430): a galaxy with more stars needs no more settled ones.
    bool as_early_as_usual = false;
    // fix.diplomacy.council_memory (set per game, #2281): what a voter remembers of the candidate's answers and gifts
    // counts for the candidate; 1.31 takes it off.
    bool fix_memory_counts_for = false;
    // use_whole_numbers: the turn of the next meeting, the votes and what a voter thinks go on beyond 32,767.
    bool whole_numbers = false;
    std::int32_t charm_bonus = 0;
    std::int32_t pick_malus = 0;
    std::int32_t government_bonus = 0;
    std::int32_t last_vote_bonus = 0;
    std::int32_t pact_bonus = 0;
    std::int32_t trade_bonus = 0;
    std::int32_t research_bonus = 0;
    std::int32_t scale_above_difficulty = 0;
    std::int32_t scale_mul = 0;
    [[nodiscard]] static Expected<CouncilRules, std::string> from_rule_file(const RuleFile& file);
};

// Numbers of the final score (endgame.*).
struct EndgameRules {
    std::int32_t area_points = 0;
    std::int32_t flag_points = 0;
    std::int32_t conquest_points = 0;
    std::int32_t antares_points = 0;
    std::int32_t orion_points = 0;
    bool no_orion = false;  // opt.galaxy.no_orion (set per game, #197): no Orion score entry
    // fix.diplomacy.surrender_technologies (set per game): a surrendering empire hands over all its technologies
    // (#783).
    bool fix_surrender_technologies = false;
    // fix.leaders.gone_stays_gone: no ship keeps the leader of an empire that is gone (#1386).
    bool fix_gone_stays_gone = false;
    // fix.leaders.no_offers_to_fallen: who was only on offer does not die with the empire (#1447).
    bool fix_no_offers_to_fallen = false;
    bool whole_numbers = false;  // use_whole_numbers: the parts and the sum of the score go on beyond 16 bits
    std::int32_t council_points = 0;
    std::int32_t time_base = 0;
    std::int32_t time_per_size = 0;
    std::int32_t start_stardate = 0;
    std::int32_t pick_budget = 0;
    std::int32_t pick_bonus = 0;
    std::int32_t pick_unit = 0;
    std::int32_t pick_flat = 0;
    std::int32_t score_round = 0;
    std::int32_t max_spies = 0;
    std::array<std::array<std::int32_t, 3>, 9> pick_codes{};

    // Reads them from the rule file.
    [[nodiscard]] static Expected<EndgameRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
