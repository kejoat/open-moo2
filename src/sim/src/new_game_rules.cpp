// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads the numbers of the new game and of the advanced start from the rule file.
#include "openmoo2/sim/new_game_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

namespace {

// The changed picks of the hard levels: groups of a count and as many pairs "pick, value" as the group has places for.
template <std::size_t R, std::size_t C>
Expected<bool, std::string> pick_changes(const RuleFile& f, std::string_view name, const RuleMatrix<R, C>& m,
                                         std::size_t group) {
    const auto most = static_cast<std::int32_t>((group - 1) / 2);
    for (std::size_t r = 0; r < R; ++r) {
        for (std::size_t c = 0; c + group <= C; c += group) {
            const std::int32_t count = m[r][c];
            if (count < 0 || count > most) {
                return Unexpected{rule_at(f, name, r, c) + ": " + std::to_string(count) +
                                  " changed picks, a group has 0.." + std::to_string(most)};
            }
            for (std::size_t k = 0; k < static_cast<std::size_t>(count); ++k) {
                const std::int32_t pick = m[r][c + 1 + 2 * k];
                if (pick < 0 || pick >= static_cast<std::int32_t>(kPickCount)) {
                    return Unexpected{rule_at(f, name, r, c + 1 + 2 * k) + ": there is no pick " +
                                      std::to_string(pick) + ", they go from 0 to " + std::to_string(kPickCount - 1)};
                }
                // Pick 0 is the number of a government; the others are levels or yes and no.
                constexpr std::int32_t kGovernments = 8;
                if (const std::int32_t value = m[r][c + 2 + 2 * k]; pick == 0 && (value < 0 || value >= kGovernments)) {
                    return Unexpected{rule_at(f, name, r, c + 2 + 2 * k) + ": there is no government " +
                                      std::to_string(value) + ", they go from 0 to 7"};
                }
            }
        }
    }
    return true;
}

}  // namespace

Expected<NewGameRules, std::string> NewGameRules::from_rule_file(const RuleFile& f) {
    NewGameRules r;
    OPENMOO2_TRY(scalar(f, "newgame.races", r.races, 1, static_cast<std::int32_t>(kRaceRows)));
    OPENMOO2_TRY(scalar(f, "newgame.banners", r.banners, 1, 8));
    OPENMOO2_TRY(scalar(f, "newgame.names_per_race", r.names_per_race, 1, 64));
    // A race has no more names than its group: a larger number (a mod, a game saved with it) draws among all of them
    // and still opens (#1992).
    if (r.names_per_race > kRulerNameGroup) {
        OPENMOO2_LOG_WARN("sim", "newgame.names_per_race is {}, a race has {} names: the draw is among those",
                          r.names_per_race, kRulerNameGroup);
        r.names_per_race = kRulerNameGroup;
    }
    OPENMOO2_TRY(scalar(f, "newgame.custom_first_difficulty", r.custom_first_difficulty, 0, 4));
    OPENMOO2_TRY(scalar(f, "newgame.custom_variants", r.custom_variants, 1, 5));
    OPENMOO2_TRY(scalar(f, "newgame.leader_tech_range", r.leader_tech_range, 1, 255));
    OPENMOO2_TRY(scalar(f, "newgame.start_stardate_x10", r.start_stardate_x10, kFirstStardate, kFirstStardate));
    OPENMOO2_TRY(row(f, "newgame.fleet_average", r.fleet_average, 0, 5));
    OPENMOO2_TRY(scalar(f, "newgame.advanced_cap", r.advanced_cap, 0, 5));
    OPENMOO2_TRY(scalar(f, "newgame.advanced_cap_tech", r.advanced_cap_tech, 0, 5));
    OPENMOO2_TRY(scalar(f, "newgame.advanced_tech", r.advanced_tech, 0, 255));
    note_limit("newgame.advanced_tech", 1, 1, 0, kResearchApps - 1);
    OPENMOO2_TRY(technology(f, "newgame.advanced_tech", 0, 0, r.advanced_tech));
    OPENMOO2_TRY(scalar(f, "newgame.advanced_treasury_add", r.advanced_treasury_add, -128, 127));
    OPENMOO2_TRY(scalar(f, "newgame.advanced_treasury_unit", r.advanced_treasury_unit, 0, 10000));
    OPENMOO2_TRY(row(f, "newgame.start_fields", r.start_fields, 1, 82));
    OPENMOO2_TRY(row(f, "newgame.start_field_counts", r.start_field_counts, 0, 82));
    OPENMOO2_TRY(row(f, "newgame.government_apps", r.government_apps, 0, 211));
    OPENMOO2_TRY(matrix(f, "newgame.excluded_apps", r.excluded_apps, 0, 211));
    OPENMOO2_TRY(row(f, "newgame.colony_building_cap", r.colony_building_cap, 0, 48));
    OPENMOO2_TRY(row(f, "newgame.colony_buildings", r.colony_buildings, 1, 48));
    OPENMOO2_TRY(scalar(f, "newgame.colony_pop_base", r.colony_pop_base, 0, 10000));
    OPENMOO2_TRY(scalar(f, "newgame.colony_pop_factor", r.colony_pop_factor, 0, 1000));
    OPENMOO2_TRY(scalar(f, "newgame.colony_pop_divisor", r.colony_pop_divisor, 1, 1000000));
    OPENMOO2_TRY(scalar(f, "newgame.colony_pop_small_limit", r.colony_pop_small_limit, 0, 42));
    OPENMOO2_TRY(scalar(f, "newgame.colony_pop_home", r.colony_pop_home, 1, 42));
    OPENMOO2_TRY(scalar(f, "newgame.freighter_base", r.freighter_base, 0, 1000));
    OPENMOO2_TRY(scalar(f, "newgame.freighter_step", r.freighter_step, 1, 1000));
    OPENMOO2_TRY(row(f, "newgame.skill_mask", r.skill_mask, 0, 2147483647));
    OPENMOO2_TRY(row(f, "newgame.skill_kind", r.skill_kind, 0, 2));
    OPENMOO2_TRY(row(f, "newgame.pick_remap", r.pick_remap, -128, 127));
    OPENMOO2_TRY(matrix(f, "newgame.race_custom", r.race_custom, -128, 127));
    OPENMOO2_TRY(pick_changes(f, "newgame.race_custom", r.race_custom, kCustomGroup));
    OPENMOO2_TRY(matrix(f, "newgame.race_extra", r.race_extra, -128, 127));
    OPENMOO2_TRY(pick_changes(f, "newgame.race_extra", r.race_extra, kExtraGroup));
    OPENMOO2_TRY(matrix(f, "newgame.ai_race_roll", r.ai_race_roll, 0, 5));
    OPENMOO2_LOG_TRACE("sim", "new game rules: read");
    return r;
}

}  // namespace openmoo2::sim
