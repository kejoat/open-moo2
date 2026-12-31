// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of the leader system, built from data/rules/<set>/leaders.rules (docs/re/leaders.md,
// docs/tools/rule-tables.md). Plain data, no I/O; see economy_rules.hpp for the pattern.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kLeaderSkillCount = 54;

// The leaders.* rows of the rule file.
struct LeaderRules {
    std::int32_t start_stardate = 0;
    std::array<std::int32_t, 6> level_start{};  // experience at which level 0..5 starts
    std::int32_t max_experience = 0;
    std::int32_t offer_lifetime = 0;
    std::int32_t max_per_kind = 0;
    std::int32_t max_total = 0;
    // A running game whose mod allowed more per kind than the screen shows (#1985): it may have more than the limit.
    bool limited_per_kind = false;
    std::int32_t first_offer_turn = 0;
    std::int32_t chance_pick_big = 0;
    std::int32_t chance_pick_small = 0;
    std::int32_t chance_hero_b_x10 = 0;
    std::int32_t offer_roll = 0;
    std::int32_t pick_tries = 0;
    std::int32_t range_divisor = 0;
    std::int32_t range_base = 0;
    std::int32_t range_pick_big = 0;
    std::int32_t range_cap = 0;
    std::array<std::int32_t, 2> never_offered{};
    std::int32_t cost_scale = 0;
    // The game has numbers of its own (mods): sums stay in 16 bits (kept16.hpp), and nobody pays for a leader who
    // finds no place (#2117). Set per game, not read from files.
    bool stop_sums = false;
    std::int32_t hero_value_a = 0;
    std::int32_t hero_value_b = 0;
    std::int32_t hero_divisor = 0;
    std::int32_t gov_gift_leader = 0;
    std::array<std::int32_t, 4> gov_gift_tech{};
    std::int32_t no_famous_leader = 0;
    std::int32_t ai_hire_margin = 0;
    std::int32_t shuffle_a_swaps = 0;
    std::int32_t shuffle_a_range = 0;
    std::int32_t shuffle_b_swaps = 0;
    std::int32_t shuffle_b_range = 0;
    std::int32_t offers_per_empire = 0;
    // The 54 skills (docs/re/leaders.md section 9): kind (0 common, 1 officer, 2 colony), mask, value, divisor, the
    // number of the E string with the name and the print format of the value (the leaders screen).
    RuleMatrix<kLeaderSkillCount, 6> skills{};

    // Set per game, not read from files (rule_fixes.hpp).
    bool fix_mind_reader_guard =
        false;  // fix.leaders.mind_reader_guard: mind readers keep a colony, not spy hunters (#812)
    // Two switches of the spies' rules (EspionageRules), here only for the words that explain the skills.
    bool words_spy_hunter = false;
    bool words_mind_reader_level = false;
    bool words_fighters = false;  // opt.combat.officers_help_fighters (#760)
    bool fix_navigator_text =
        false;  // fix.leaders.navigator_text: the panel names the speed a pilot really gives (#814)
    bool fix_navigator_at_once = false;    // fix.leaders.navigator_at_once: a fleet under way follows its pilot (#815)
    bool fix_discovery_first = false;      // fix.leaders.discovery_first: a hero found joins before an offer (#817)
    bool fix_gone_stays_gone = false;      // fix.leaders.gone_stays_gone: nobody serves without an employer (#1386)
    bool fix_only_serving = false;         // fix.leaders.only_serving: a level gained elsewhere is no news (#1424)
    bool fix_no_offers_to_fallen = false;  // fix.leaders.no_offers_to_fallen: nobody offers to a fallen empire (#1425)
    bool fix_traveller_survives = false;   // fix.leaders.traveller_survives: not aboard, not lost (#1426)
    bool no_home_no_shortcut = false;      // use_whole_numbers: without a home world no ship is "at home" (#2665)

    // Reads and validates every leaders.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<LeaderRules, std::string> from_rule_file(const RuleFile& file);
};

// The same rules for the screens, with the spy skills' values printed as points: "+4" instead of "+4%"
// (fix.ui.spy_points). They are added to a roll of 1 to 100.
[[nodiscard]] LeaderRules with_spy_points(LeaderRules rules);

}  // namespace openmoo2::sim
