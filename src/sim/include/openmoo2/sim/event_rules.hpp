// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of the random events, built from data/rules/<set>/events.rules (docs/re/events.md,
// docs/tools/rule-tables.md). Plain data, no I/O; an event is its kind number.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

inline constexpr int kEventKinds = 36;

// Numbers of the random events (events.*).
struct EventRules {
    std::int32_t start_stardate = 0;
    std::array<std::int32_t, kEventKinds> good{};
    std::array<std::int32_t, 10> planet_food{};
    std::array<std::int32_t, 4> event_luck_divisor{};
    std::int32_t event_luck_roll = 0;
    std::int32_t trigger_roll = 0;
    std::int32_t first_turn = 0;
    std::int32_t warmup = 0;
    std::array<std::array<std::int32_t, 2>, 5> chance_scale{};
    std::int32_t random_kinds = 0;
    std::int32_t tries = 0;
    std::int32_t late_turn = 0;
    std::array<std::int32_t, 5> star_kind_turn{};
    std::int32_t min_treasury = 0;
    std::int32_t min_threat = 0;
    std::int32_t max_treaty = 0;
    std::int32_t habitable_type = 0;
    std::int32_t barren_type = 0;
    std::int32_t rich_above = 0;
    std::int32_t poor_below = 0;
    std::int32_t pick_tries = 0;
    std::int32_t star_tries = 0;
    std::int32_t star_fail = 0;
    std::array<std::int32_t, 5> pirate_mul{};
    std::int32_t pirate_div = 0;
    std::int32_t pirate_min = 0;
    std::int32_t impact_roll = 0;
    std::int32_t impact_base = 0;
    std::int32_t impact_scale = 0;
    std::int32_t timer_roll = 0;
    std::int32_t timer_base = 0;
    std::int32_t cash_roll = 0;
    std::int32_t cash_base = 0;
    std::int32_t cash_div = 0;
    std::int32_t bonus_step = 0;
    std::int32_t bonus_unit = 0;
    std::int32_t research_loss_roll = 0;
    std::int32_t research_loss_dif = 0;
    std::int32_t min_research = 0;
    std::int32_t theft_roll = 0;
    std::int32_t theft_base = 0;
    std::int32_t end_chance = 0;
    std::int32_t end_after = 0;
    std::int32_t max_timer = 0;
    std::int32_t damage_div = 0;
    std::int32_t damage_roll = 0;
    std::int32_t quake_roll = 0;
    std::int32_t rich_loss = 0;
    std::int32_t rich_gain = 0;
    std::int32_t rich_max = 0;
    std::int32_t flux_planet_type = 0;
    std::int32_t dead_planet_type = 0;
    std::int32_t slot_period = 0;
    std::int32_t extra_roll = 0;
    std::int32_t extra_turn = 0;

    // Set per game, not read from files (rule_fixes.hpp).
    bool fix_diplomatic_events = false;      // fix.events.diplomatic_events: any empire known, and it feels it (#819)
    bool fix_pirate_loot = false;            // fix.events.pirate_loot: the loot of a large treasury (#821)
    bool fix_supernova_no_research = false;  // fix.events.supernova_no_research: a least amount of work (#822)
    bool fix_finished_events = false;        // fix.events.finished_stays_finished: over is over (#823, #827)
    bool fix_new_owner = false;              // fix.events.new_owner: a colony's event goes to its new owner (#2125)
    bool fix_flux_test = false;              // fix.events.flux_test: comets and monsters without a flux only (#824)
    bool fix_traveller_survives = false;     // fix.leaders.traveller_survives: not aboard, not lost (#1426)
    bool fix_monster_news = false;           // fix.events.monster_news: every deed of a monster is told once (#825)
    bool fix_no_research_field = false;      // fix.events.no_research_field: no research, no event about it (#1285)
    bool research_comes_first = false;       // fix.turn.economy_step_first: this turn's breakthrough is over (#2003)
    bool come_again = false;                 // opt.events.come_again: a kind that is over is free again later (#1284)
    bool fix_order_of_people = false;        // fix.turn.order_of_people: whom any human knows, not the last one (#1460)
    bool fix_large_empires = false;          // fix.events.large_empires: the lead of a victim counts in full (#1793)
    bool whole_numbers = false;              // use_whole_numbers: the work at a supernova has more than 16 bits

    // Reads them from the rule file.
    [[nodiscard]] static Expected<EventRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
