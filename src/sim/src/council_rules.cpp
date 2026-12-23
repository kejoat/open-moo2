// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads the numbers of the galactic council and of the final score from the rule file.
#include "openmoo2/sim/council_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

Expected<CouncilRules, std::string> CouncilRules::from_rule_file(const RuleFile& f) {
    CouncilRules r;
    OPENMOO2_TRY(scalar(f, "council.start_stardate", r.start_stardate, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.first_turn", r.first_turn, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.interval", r.interval, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.min_empires", r.min_empires, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.vote_roll", r.vote_roll, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.war_score", r.war_score, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.ally_score", r.ally_score, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.like_plus", r.like_plus, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.dislike_minus", r.dislike_minus, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.abstain_event", r.abstain_event, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.event_for", r.event_for, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.event_against", r.event_against, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.vote_divisor", r.vote_divisor, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.need_mul", r.need_mul, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.need_add", r.need_add, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.need_div", r.need_div, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.opinion_weight", r.opinion_weight, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.word_weight", r.word_weight, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.war_with_other_bonus", r.war_with_other_bonus, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.orion_bonus", r.orion_bonus, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.charm_bonus", r.charm_bonus, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.pick_malus", r.pick_malus, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.government_bonus", r.government_bonus, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.last_vote_bonus", r.last_vote_bonus, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.pact_bonus", r.pact_bonus, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.trade_bonus", r.trade_bonus, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.research_bonus", r.research_bonus, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.scale_above_difficulty", r.scale_above_difficulty, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.scale_mul", r.scale_mul, -100000, 1000000));
    // Both are used as divisors.
    if (r.vote_divisor < 1 || r.need_div < 1) {
        return Unexpected{at(*f.find("council.vote_divisor"), "council.vote_divisor") +
                          ": the divisors must be positive"};
    }
    OPENMOO2_LOG_TRACE("sim", "council rules: read");
    return r;
}

Expected<EndgameRules, std::string> EndgameRules::from_rule_file(const RuleFile& f) {
    EndgameRules r;
    OPENMOO2_TRY(scalar(f, "endgame.area_points", r.area_points, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.flag_points", r.flag_points, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.conquest_points", r.conquest_points, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.antares_points", r.antares_points, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.orion_points", r.orion_points, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.council_points", r.council_points, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.time_base", r.time_base, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.time_per_size", r.time_per_size, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.start_stardate", r.start_stardate, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.pick_budget", r.pick_budget, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.pick_bonus", r.pick_bonus, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.pick_unit", r.pick_unit, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.pick_flat", r.pick_flat, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.score_round", r.score_round, 0, 1000000));
    OPENMOO2_TRY(scalar(f, "endgame.max_spies", r.max_spies, 0, 1000000));
    OPENMOO2_TRY(
        read_table(f, "endgame.pick_codes", 9, 3, -128, 255,
                   [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) { r.pick_codes[row][col] = v; }));
    OPENMOO2_LOG_TRACE("sim", "endgame rules: read");
    return r;
}

}  // namespace openmoo2::sim
