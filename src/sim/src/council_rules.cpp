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
    // An amount times a number of 16 bits stays below 32 bits (#1468).
    constexpr std::int32_t kMostAmount = 10000;
    OPENMOO2_TRY(scalar(f, "council.start_stardate", r.start_stardate, kFirstStardate, kFirstStardate));
    OPENMOO2_TRY(scalar(f, "council.first_turn", r.first_turn, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.interval", r.interval, 1, 30000));
    OPENMOO2_TRY(scalar(f, "council.min_empires", r.min_empires, -100000, 1000000));
    OPENMOO2_TRY(scalar(f, "council.vote_roll", r.vote_roll, 1, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.war_score", r.war_score, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.ally_score", r.ally_score, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.like_plus", r.like_plus, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.dislike_minus", r.dislike_minus, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.abstain_event", r.abstain_event, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.event_for", r.event_for, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.event_against", r.event_against, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.vote_divisor", r.vote_divisor, 1, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.need_mul", r.need_mul, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.need_add", r.need_add, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.need_div", r.need_div, 1, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.opinion_weight", r.opinion_weight, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.word_weight", r.word_weight, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.war_with_other_bonus", r.war_with_other_bonus, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.orion_bonus", r.orion_bonus, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.charm_bonus", r.charm_bonus, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.pick_malus", r.pick_malus, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.government_bonus", r.government_bonus, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.last_vote_bonus", r.last_vote_bonus, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.pact_bonus", r.pact_bonus, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.trade_bonus", r.trade_bonus, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.research_bonus", r.research_bonus, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.scale_above_difficulty", r.scale_above_difficulty, -kMostAmount, kMostAmount));
    OPENMOO2_TRY(scalar(f, "council.scale_mul", r.scale_mul, -kMostAmount, kMostAmount));
    OPENMOO2_LOG_TRACE("sim", "council rules: read");
    return r;
}

Expected<EndgameRules, std::string> EndgameRules::from_rule_file(const RuleFile& f) {
    EndgameRules r;
    constexpr std::int32_t kMostPoints = 30000;  // as above
    OPENMOO2_TRY(scalar(f, "endgame.area_points", r.area_points, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.flag_points", r.flag_points, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.conquest_points", r.conquest_points, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.antares_points", r.antares_points, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.orion_points", r.orion_points, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.council_points", r.council_points, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.time_base", r.time_base, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.time_per_size", r.time_per_size, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.start_stardate", r.start_stardate, kFirstStardate, kFirstStardate));
    OPENMOO2_TRY(scalar(f, "endgame.pick_budget", r.pick_budget, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.pick_bonus", r.pick_bonus, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.pick_unit", r.pick_unit, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.pick_flat", r.pick_flat, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.score_round", r.score_round, 0, kMostPoints));
    OPENMOO2_TRY(scalar(f, "endgame.max_spies", r.max_spies, 0, 63));  // a record has six bits for them
    OPENMOO2_TRY(
        read_table(f, "endgame.pick_codes", 9, 3, -128, 255,
                   [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) { r.pick_codes[row][col] = v; }));
    // The score knows a pick again by what a record holds for it, and that is newgame.pick_remap's: a mod has to
    // change one table only (#1987). The shipped numbers are the same.
    if (const RuleTable* remap = f.find("newgame.pick_remap"); remap != nullptr && remap->values.size() == 31) {
        for (std::size_t group = 0; group < r.pick_codes.size(); ++group) {
            for (std::size_t option = 0; option < 3; ++option) {
                r.pick_codes[group][option] = remap->values[3 * (group + 1) + option + 1];
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "endgame rules: read");
    return r;
}

}  // namespace openmoo2::sim
