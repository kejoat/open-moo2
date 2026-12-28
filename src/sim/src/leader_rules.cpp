// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Loads the leader rules (leader_rules.hpp) from the rule file.
#include "openmoo2/sim/leader_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

// All leaders.* values; the level thresholds must rise.
Expected<LeaderRules, std::string> LeaderRules::from_rule_file(const RuleFile& f) {
    LeaderRules r;
    OPENMOO2_TRY(scalar(f, "leaders.start_stardate", r.start_stardate, kFirstStardate, kFirstStardate));
    OPENMOO2_TRY(row(f, "leaders.level_start", r.level_start, 0, 32767));
    for (std::size_t i = 1; i < r.level_start.size(); ++i) {
        if (r.level_start[i] <= r.level_start[i - 1]) {
            return Unexpected{rule_at(f, "leaders.level_start", 0, i) + " must be larger than " +
                              rule_number(f, "leaders.level_start", 0, i - 1)};
        }
    }
    OPENMOO2_TRY(scalar(f, "leaders.max_experience", r.max_experience, 0, 32766));
    OPENMOO2_TRY(scalar(f, "leaders.offer_lifetime", r.offer_lifetime, 0, 126));
    OPENMOO2_TRY(scalar(f, "leaders.max_per_kind", r.max_per_kind, 1, 67));
    OPENMOO2_TRY(scalar(f, "leaders.max_total", r.max_total, 1, 134));
    // The screen of the leaders has four places for each kind; a fifth leader could not be reached (#1985).
    constexpr std::int32_t kMostPerKind = 4, kMostLeaders = 2 * kMostPerKind;
    note_limit("leaders.max_per_kind", 1, 1, 1, kMostPerKind);
    note_limit("leaders.max_total", 1, 1, 1, kMostLeaders);
    r.limited_per_kind = r.max_per_kind > kMostPerKind;
    OPENMOO2_TRY(narrowed(f, "leaders.max_per_kind", 0, 0, r.max_per_kind, 1, kMostPerKind, kMostPerKind));
    OPENMOO2_TRY(narrowed(f, "leaders.max_total", 0, 0, r.max_total, 1, kMostLeaders, kMostLeaders));
    OPENMOO2_TRY(scalar(f, "leaders.first_offer_turn", r.first_offer_turn, 0, 10000));
    OPENMOO2_TRY(scalar(f, "leaders.chance_pick_big", r.chance_pick_big, 0, 1000));
    OPENMOO2_TRY(scalar(f, "leaders.chance_pick_small", r.chance_pick_small, 0, 1000));
    OPENMOO2_TRY(scalar(f, "leaders.chance_hero_b_x10", r.chance_hero_b_x10, 0, 1000));
    OPENMOO2_TRY(scalar(f, "leaders.offer_roll", r.offer_roll, 1, 10000));
    OPENMOO2_TRY(scalar(f, "leaders.pick_tries", r.pick_tries, 0, 10000));
    OPENMOO2_TRY(scalar(f, "leaders.range_divisor", r.range_divisor, 1, 1000));
    OPENMOO2_TRY(scalar(f, "leaders.range_base", r.range_base, 0, 1000));
    OPENMOO2_TRY(scalar(f, "leaders.range_pick_big", r.range_pick_big, 0, 1000));
    OPENMOO2_TRY(scalar(f, "leaders.range_cap", r.range_cap, 1, 67));
    OPENMOO2_TRY(row(f, "leaders.never_offered", r.never_offered, 0, 66));
    OPENMOO2_TRY(scalar(f, "leaders.cost_scale", r.cost_scale, 0, 1000));
    OPENMOO2_TRY(scalar(f, "leaders.hero_value_a", r.hero_value_a, 0, 10000));
    OPENMOO2_TRY(scalar(f, "leaders.hero_value_b", r.hero_value_b, 0, 10000));
    OPENMOO2_TRY(scalar(f, "leaders.hero_divisor", r.hero_divisor, 1, 1000));
    OPENMOO2_TRY(scalar(f, "leaders.gov_gift_leader", r.gov_gift_leader, 0, 66));
    OPENMOO2_TRY(row(f, "leaders.gov_gift_tech", r.gov_gift_tech, 0, 255));
    OPENMOO2_TRY(technologies(f, "leaders.gov_gift_tech", r.gov_gift_tech));
    OPENMOO2_TRY(scalar(f, "leaders.no_famous_leader", r.no_famous_leader, 0, 66));
    OPENMOO2_TRY(scalar(f, "leaders.ai_hire_margin", r.ai_hire_margin, 0, 30000));
    OPENMOO2_TRY(scalar(f, "leaders.shuffle_a_swaps", r.shuffle_a_swaps, 0, 1000));
    OPENMOO2_TRY(scalar(f, "leaders.shuffle_a_range", r.shuffle_a_range, 1, 67));
    OPENMOO2_TRY(scalar(f, "leaders.shuffle_b_swaps", r.shuffle_b_swaps, 0, 1000));
    OPENMOO2_TRY(scalar(f, "leaders.shuffle_b_range", r.shuffle_b_range, 1, 67));
    OPENMOO2_TRY(scalar(f, "leaders.offers_per_empire", r.offers_per_empire, 0, 10));
    OPENMOO2_TRY(matrix(f, "leaders.skill", r.skills, 0, 524288));
    // The value of a skill is divided by its divisor wherever it is worked out: the turn, the battles, the screens.
    for (std::size_t i = 0; i < r.skills.size(); ++i) {
        if (r.skills[i][3] < 1) {
            return Unexpected{rule_at(f, "leaders.skill", i, 3) +
                              ": a skill is divided by this number, so it must be at least 1"};
        }
    }
    OPENMOO2_LOG_TRACE("sim", "leader rules read");
    return r;
}

LeaderRules with_spy_points(LeaderRules rules) {
    constexpr std::array<std::size_t, 4> kSpySkills{44, 45, 48, 49};  // attack and defence, plain and improved
    constexpr std::size_t kFormat = 5;
    constexpr std::int32_t kPlus = 1;  // "+%d"
    for (const std::size_t skill : kSpySkills) {
        rules.skills[skill][kFormat] = kPlus;
    }
    return rules;
}

}  // namespace openmoo2::sim
