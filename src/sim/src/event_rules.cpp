// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads and range-checks the random event numbers from the rule file.
#include "openmoo2/sim/event_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

Expected<EventRules, std::string> EventRules::from_rule_file(const RuleFile& f) {
    EventRules r;
    OPENMOO2_TRY(scalar(f, "events.start_stardate", r.start_stardate, kFirstStardate, kFirstStardate));
    OPENMOO2_TRY(row(f, "events.good", r.good, 0, 1));
    OPENMOO2_TRY(row(f, "events.planet_food", r.planet_food, -20, 20));
    OPENMOO2_TRY(row(f, "events.event_luck_divisor", r.event_luck_divisor, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.event_luck_roll", r.event_luck_roll, 1, 100000));
    OPENMOO2_TRY(scalar(f, "events.trigger_roll", r.trigger_roll, 1, 100000));
    OPENMOO2_TRY(scalar(f, "events.first_turn", r.first_turn, 0, 10000));
    OPENMOO2_TRY(scalar(f, "events.warmup", r.warmup, 0, 1000));
    OPENMOO2_TRY(
        read_table(f, "events.chance_scale", 5, 2, 1, 1000,
                   [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) { r.chance_scale[row][col] = v; }));
    OPENMOO2_TRY(scalar(f, "events.random_kinds", r.random_kinds, 1, 36));
    OPENMOO2_TRY(scalar(f, "events.tries", r.tries, 0, 100));
    OPENMOO2_TRY(scalar(f, "events.late_turn", r.late_turn, 0, 100000));
    OPENMOO2_TRY(row(f, "events.star_kind_turn", r.star_kind_turn, 0, 100000));
    OPENMOO2_TRY(scalar(f, "events.min_treasury", r.min_treasury, 0, 1'000'000));
    OPENMOO2_TRY(scalar(f, "events.min_threat", r.min_threat, 0, 1000));
    OPENMOO2_TRY(scalar(f, "events.max_treaty", r.max_treaty, 0, 255));
    OPENMOO2_TRY(scalar(f, "events.habitable_type", r.habitable_type, 0, 255));
    OPENMOO2_TRY(scalar(f, "events.barren_type", r.barren_type, 0, 255));
    OPENMOO2_TRY(scalar(f, "events.rich_above", r.rich_above, 0, 255));
    OPENMOO2_TRY(scalar(f, "events.poor_below", r.poor_below, 0, 255));
    OPENMOO2_TRY(scalar(f, "events.pick_tries", r.pick_tries, 0, 100000));
    OPENMOO2_TRY(scalar(f, "events.star_tries", r.star_tries, 0, 100000));
    OPENMOO2_TRY(scalar(f, "events.star_fail", r.star_fail, 0, 100000));
    OPENMOO2_TRY(row(f, "events.pirate_mul", r.pirate_mul, 0, 1000));
    OPENMOO2_TRY(scalar(f, "events.pirate_div", r.pirate_div, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.pirate_min", r.pirate_min, 0, 1000));
    OPENMOO2_TRY(scalar(f, "events.impact_roll", r.impact_roll, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.impact_base", r.impact_base, 0, 1000));
    OPENMOO2_TRY(scalar(f, "events.impact_scale", r.impact_scale, 0, 1000));
    OPENMOO2_TRY(scalar(f, "events.timer_roll", r.timer_roll, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.timer_base", r.timer_base, 0, 1000));
    OPENMOO2_TRY(scalar(f, "events.cash_roll", r.cash_roll, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.cash_base", r.cash_base, 0, 1000));
    OPENMOO2_TRY(scalar(f, "events.cash_div", r.cash_div, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.bonus_step", r.bonus_step, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.bonus_unit", r.bonus_unit, 0, 100000));
    OPENMOO2_TRY(scalar(f, "events.research_loss_roll", r.research_loss_roll, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.research_loss_dif", r.research_loss_dif, 0, 1000));
    OPENMOO2_TRY(scalar(f, "events.min_research", r.min_research, 0, 100000));
    OPENMOO2_TRY(scalar(f, "events.theft_roll", r.theft_roll, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.theft_base", r.theft_base, 0, 1000));
    OPENMOO2_TRY(scalar(f, "events.end_chance", r.end_chance, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.end_after", r.end_after, 0, 126));
    OPENMOO2_TRY(scalar(f, "events.max_timer", r.max_timer, 0, 126));
    OPENMOO2_TRY(scalar(f, "events.damage_div", r.damage_div, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.damage_roll", r.damage_roll, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.quake_roll", r.quake_roll, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.rich_loss", r.rich_loss, 0, 10));
    OPENMOO2_TRY(scalar(f, "events.rich_gain", r.rich_gain, 0, 10));
    OPENMOO2_TRY(scalar(f, "events.rich_max", r.rich_max, 0, 255));
    OPENMOO2_TRY(scalar(f, "events.flux_planet_type", r.flux_planet_type, 0, 9));
    OPENMOO2_TRY(scalar(f, "events.dead_planet_type", r.dead_planet_type, 0, 9));
    OPENMOO2_TRY(scalar(f, "events.slot_period", r.slot_period, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.extra_roll", r.extra_roll, 1, 1000));
    OPENMOO2_TRY(scalar(f, "events.extra_turn", r.extra_turn, 0, 10000));
    OPENMOO2_LOG_TRACE("sim", "event rules: read");
    return r;
}

}  // namespace openmoo2::sim
