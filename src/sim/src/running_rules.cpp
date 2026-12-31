// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The marks for a running game (running_rules.hpp, #1094) and what a change needs besides the new rules.
#include "openmoo2/sim/running_rules.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/turn.hpp"
#include "turn_campaign.hpp"

namespace openmoo2::sim {
namespace {

using M = RunningMark;
struct Marked {
    std::string_view id;
    RunningMark mark;
};

// Sorted by id. `open` only when every place that reads the switch was looked at: what it stores, what counts from an
// earlier moment, computer players with a plan, saves and recordings. In doubt it stays locked.
constexpr auto kMarks = std::to_array<Marked>({
    {"fix.ai.better_shield", M::open},
    {"fix.ai.character_picks", M::game_made},
    {"fix.ai.colony_worth_flags", M::open},
    {"fix.ai.design_rival", M::open},
    {"fix.ai.fighter_space", M::open},
    {"fix.ai.heavy_mount", M::open},
    {"fix.ai.plan_owner", M::open},
    {"fix.ai.revenge_plan", M::open},
    {"fix.ai.secret_attacks", M::open},
    {"fix.ai.settlers_when_behind", M::open},
    {"fix.ai.ships_on_order", M::open},
    {"fix.ai.shortage_as_wealth", M::open},
    {"fix.ai.spy_groups", M::open},
    {"fix.ai.spy_targets", M::open},
    {"fix.ai.strong_ships", M::open},
    {"fix.colony.base_needs_place", M::open},
    {"fix.colony.bought_item_locked", M::open},
    {"fix.colony.conquered_purchase", M::open},
    {"fix.colony.foreign_outpost_safe", M::open},
    {"fix.colony.garrison_limit", M::open},
    {"fix.colony.lost_refit_officer", M::open},
    {"fix.colony.refit_taken_back", M::open},
    {"fix.colony.repeat_cancel_after_purchase", M::open},
    {"fix.colony.settler_job_check", M::open},
    {"fix.colony.spy_without_room", M::open},
    {"fix.combat.battle_signs", M::open},
    {"fix.combat.black_hole_retreat", M::open},
    {"fix.combat.board_once", M::open},
    {"fix.combat.bombing_loads", M::open},
    {"fix.combat.broken_cloak", M::open},
    {"fix.combat.broken_weapon_fires", M::open},
    {"fix.combat.capture_crew", M::open},
    {"fix.combat.captured_carrier_fighters", M::open},
    {"fix.combat.captured_retreat", M::open},
    {"fix.combat.captured_ship_rests", M::open},
    {"fix.combat.damage_quirks", M::open},
    {"fix.combat.defence_range_at_moment", M::open},
    {"fix.combat.explosion_draws", M::open},
    {"fix.combat.fast_ships_without_drive", M::open},
    {"fix.combat.fighter_aim_point", M::open},
    {"fix.combat.fighter_beam_maximum", M::open},
    {"fix.combat.fighters_own_target", M::open},
    {"fix.combat.fighters_reload", M::open},
    {"fix.combat.fled_ship_saved", M::open},
    {"fix.combat.frozen_ship_out", M::open},
    {"fix.combat.guardian_must_fall", M::open},
    {"fix.combat.hidden_ship_untouchable", M::open},
    {"fix.combat.immobile_ship_end", M::open},
    {"fix.combat.initiative_fraction", M::open},
    {"fix.combat.jump_breaks_beam", M::open},
    {"fix.combat.jump_reach", M::open},
    {"fix.combat.keep_target", M::open},
    {"fix.combat.last_ship_ends_turn", M::open},
    {"fix.combat.lost_colony_retreat", M::open},
    {"fix.combat.minefield_winner", M::open},
    {"fix.combat.missile_field_share", M::open},
    {"fix.combat.modes_hold_fire", M::open},
    {"fix.combat.out_of_range_reads", M::open},
    {"fix.combat.planet_range", M::open},
    {"fix.combat.point_defence_off", M::open},
    {"fix.combat.raid_last_system", M::open},
    {"fix.combat.repaired_parts_work", M::open},
    {"fix.combat.screen_independent_rules", M::open},
    {"fix.combat.ship_without_shots", M::open},
    {"fix.combat.ships_on_the_map", M::open},
    {"fix.combat.sphere_reach", M::open},
    {"fix.combat.strong_volleys", M::open},
    {"fix.combat.system_exact_damage", M::open},
    {"fix.combat.turn_missile_warning", M::open},
    {"fix.design.largest_class_simple", M::open},
    {"fix.design.miniaturization_loop", M::no_effect},
    {"fix.design.own_prices", M::open},
    {"fix.design.refit_condition", M::open},
    {"fix.design.refit_value", M::open},
    {"fix.design.research_prices", M::open},
    {"fix.design.tech_of_player_zero", M::open},
    {"fix.diplomacy.council_memory", M::open},
    {"fix.diplomacy.counter_overflow", M::open},
    {"fix.diplomacy.demand_dear_tech", M::open},
    {"fix.diplomacy.exchange_demanded_tech", M::open},
    {"fix.diplomacy.exchange_is_yes", M::open},
    {"fix.diplomacy.growth_after_350", M::open},
    {"fix.diplomacy.human_exchange_list", M::open},
    {"fix.diplomacy.joint_war_price", M::open},
    {"fix.diplomacy.only_own_goods", M::open},
    {"fix.diplomacy.outdated_requests", M::open},
    {"fix.diplomacy.person_after_computer", M::open},
    {"fix.diplomacy.promised_war", M::open},
    {"fix.diplomacy.relation_overflow", M::open},
    {"fix.diplomacy.right_names", M::open},
    {"fix.diplomacy.spy_truce_pair", M::open},
    {"fix.diplomacy.surrender_technologies", M::open},
    {"fix.diplomacy.treaty_end_penalty", M::open},
    {"fix.economy.food_from_production", M::open},
    {"fix.economy.job_memory", M::open},
    {"fix.economy.scrap_count", M::open},
    {"fix.events.arrival_without_zoom", M::no_effect},
    {"fix.events.diplomatic_events", M::open},
    {"fix.events.finished_stays_finished", M::open},
    {"fix.events.flux_test", M::open},
    {"fix.events.large_empires", M::open},
    {"fix.events.monster_end_told", M::open},
    {"fix.events.monster_leaves_once", M::open},
    {"fix.events.monster_news", M::open},
    {"fix.events.new_owner", M::open},
    {"fix.events.no_research_field", M::open},
    {"fix.events.pirate_loot", M::open},
    {"fix.events.supernova_no_research", M::open},
    {"fix.events.waste_for_all", M::open},
    {"fix.fleets.captured_not_relocated", M::open},
    {"fix.fleets.chain_bounds", M::no_effect},
    {"fix.fleets.consumed_ship_revive", M::no_effect},
    {"fix.fleets.settlers_together", M::open},
    {"fix.fleets.turns_after_lost_colony", M::open},
    {"fix.galaxy.generator_quirks", M::game_made},
    {"fix.galaxy.home_planet_minimum", M::game_made},
    {"fix.galaxy.lone_wormhole", M::game_made},
    {"fix.galaxy.nebula_kind_repeat", M::game_made},
    {"fix.galaxy.nebula_mark", M::does_not_fit},
    {"fix.galaxy.neighbour_promise", M::game_made},
    {"fix.invaders.bomb_arc", M::open},
    {"fix.invaders.counts_less", M::open},
    {"fix.invaders.home_fighters", M::open},
    {"fix.invaders.tables_in_save", M::does_not_fit},
    {"fix.invaders.waves_go_on", M::open},
    {"fix.leaders.captured_on_the_way", M::open},
    {"fix.leaders.discovery_first", M::open},
    {"fix.leaders.gone_stays_gone", M::open},
    {"fix.leaders.mind_reader_guard", M::open},
    {"fix.leaders.mind_reader_level", M::open},
    {"fix.leaders.navigator_at_once", M::open},
    {"fix.leaders.navigator_text", M::open},
    {"fix.leaders.no_offers_to_fallen", M::open},
    {"fix.leaders.only_serving", M::open},
    {"fix.leaders.spy_hunter", M::open},
    {"fix.leaders.traveller_survives", M::open},
    {"fix.newgame.advanced_start_lists", M::game_made},
    {"fix.newgame.mutation_choices", M::open},
    {"fix.popup.colony_numbers", M::open},
    {"fix.popup.colony_ship_count", M::open},
    {"fix.popup.freighter_box", M::open},
    {"fix.research.ai_pick_nothing_finishable", M::open},
    {"fix.research.ai_quirks", M::open},
    {"fix.research.chain_self_loop", M::open},
    {"fix.research.first_turn_points", M::open},
    {"fix.research.repair_tech_offer", M::does_not_fit},
    {"fix.specials.claimed_system_keeps_planets", M::open},
    {"fix.turn.economy_step_first", M::open},
    {"fix.turn.order_of_people", M::open},
    {"fix.ui.artifact_technologies", M::open},
    {"fix.ui.battle_report_names", M::open},
    {"fix.ui.build_time", M::open},
    {"fix.ui.captured_label", M::open},
    {"fix.ui.fleet_scroll_bar", M::open},
    {"fix.ui.guardian_technologies", M::open},
    {"fix.ui.hidden_ship_counts", M::open},
    {"fix.ui.last_race_text", M::game_made},
    {"fix.ui.list_put_back", M::open},
    {"fix.ui.load_list_month", M::no_effect},
    {"fix.ui.load_slot_number", M::no_effect},
    {"fix.ui.lone_repeat", M::open},
    {"fix.ui.map_stays", M::no_effect},
    {"fix.ui.message_to_colony", M::open},
    {"fix.ui.modem_info_button_disabled", M::no_effect},
    {"fix.ui.no_false_vesa_message", M::no_effect},
    {"fix.ui.no_last_race_button_multiplayer", M::game_made},
    {"fix.ui.no_transport_text", M::open},
    {"fix.ui.panel_after_order", M::open},
    {"fix.ui.panel_place", M::open},
    {"fix.ui.planet_numbers", M::open},
    {"fix.ui.planets_both_ships", M::open},
    {"fix.ui.planets_send_choice", M::open},
    {"fix.ui.points_after_landing", M::open},
    {"fix.ui.queue_moves", M::open},
    {"fix.ui.race_selection_custom_button", M::no_effect},
    {"fix.ui.race_traits_all", M::open},
    {"fix.ui.redraw_bounds_checks", M::no_effect},
    {"fix.ui.refused_boarding_list", M::open},
    {"fix.ui.relocate_unexplored", M::open},
    {"fix.ui.repeat_cost_shown", M::open},
    {"fix.ui.research_turns", M::open},
    {"fix.ui.right_button_after_load", M::no_effect},
    {"fix.ui.score_icons", M::open},
    {"fix.ui.scrap_message", M::open},
    {"fix.ui.serious_reports", M::open},
    {"fix.ui.settlers_lost", M::open},
    {"fix.ui.ship_numbers", M::open},
    {"fix.ui.spy_points", M::open},
    {"fix.ui.star_and_planet_icons", M::open},
    {"fix.ui.system_question_side", M::open},
    {"fix.ui.trip_report", M::open},
    {"fix.ui.troop_numbers", M::open},
    {"fix.ui.unexplored_star_name", M::open},
    {"fix.ui.unseen_guard", M::open},
    {"fix.ui.values_in_sentences", M::open},
    {"opt.colony.repeat_settlement_base", M::open},
    {"opt.combat.auto_may_retreat", M::open},
    {"opt.combat.black_holes_all_lost", M::open},
    {"opt.combat.black_holes_defender_lost", M::open},
    {"opt.combat.computer_destroys_planets", M::open},
    {"opt.combat.distance_counts_less", M::open},
    {"opt.combat.distance_counts_more", M::open},
    {"opt.combat.distance_counts_much_less", M::open},
    {"opt.combat.distance_counts_much_more", M::open},
    {"opt.combat.officers_help_fighters", M::open},
    {"opt.combat.one_shot_each", M::open},
    {"opt.combat.ship_initiative", M::open},
    {"opt.combat.special_destroys_with_initiative", M::open},
    {"opt.council.as_early_as_usual", M::open},
    {"opt.diplomacy.small_technologies_less", M::open},
    {"opt.events.come_again", M::open},
    {"opt.galaxy.abundant_planets", M::game_made},
    {"opt.galaxy.abundant_space_monsters", M::game_made},
    {"opt.galaxy.abundant_specials", M::game_made},
    {"opt.galaxy.closer_homes", M::game_made},
    {"opt.galaxy.double_stars", M::game_made},
    {"opt.galaxy.farther_homes", M::game_made},
    {"opt.galaxy.fewer_planets", M::game_made},
    {"opt.galaxy.fewer_space_monsters", M::game_made},
    {"opt.galaxy.fewer_specials", M::game_made},
    {"opt.galaxy.five_planet_homes", M::game_made},
    {"opt.galaxy.friendlier_climates", M::game_made},
    {"opt.galaxy.half_more_stars", M::game_made},
    {"opt.galaxy.half_stars", M::game_made},
    {"opt.galaxy.harsher_climates", M::game_made},
    {"opt.galaxy.larger_planets", M::game_made},
    {"opt.galaxy.lots_of_planets", M::game_made},
    {"opt.galaxy.lots_of_space_monsters", M::game_made},
    {"opt.galaxy.lots_of_specials", M::game_made},
    {"opt.galaxy.more_planets", M::game_made},
    {"opt.galaxy.more_space_monsters", M::game_made},
    {"opt.galaxy.more_specials", M::game_made},
    {"opt.galaxy.no_black_holes", M::game_made},
    {"opt.galaxy.no_nebulae", M::game_made},
    {"opt.galaxy.no_orion", M::does_not_fit},
    {"opt.galaxy.no_space_monsters", M::game_made},
    {"opt.galaxy.no_splinter_worlds", M::game_made},
    {"opt.galaxy.no_wormholes", M::game_made},
    {"opt.galaxy.poorer_minerals", M::game_made},
    {"opt.galaxy.quarter_more_stars", M::game_made},
    {"opt.galaxy.rare_planets", M::game_made},
    {"opt.galaxy.rare_space_monsters", M::game_made},
    {"opt.galaxy.rare_specials", M::game_made},
    {"opt.galaxy.rich_neighbour_planet", M::game_made},
    {"opt.galaxy.richer_home_systems", M::game_made},
    {"opt.galaxy.richer_minerals", M::game_made},
    {"opt.galaxy.shape_16_9", M::game_made},
    {"opt.galaxy.shape_21_9", M::game_made},
    {"opt.galaxy.shape_32_9", M::game_made},
    {"opt.galaxy.smaller_planets", M::game_made},
    {"opt.galaxy.star_cluster", M::game_made},
    {"opt.galaxy.three_quarter_stars", M::game_made},
    {"opt.galaxy.three_quarters_more_stars", M::game_made},
    {"opt.galaxy.triple_stars", M::game_made},
    {"opt.galaxy.very_rare_planets", M::game_made},
    {"opt.galaxy.very_rare_space_monsters", M::game_made},
    {"opt.galaxy.very_rare_specials", M::game_made},
    {"opt.galaxy.wide", M::game_made},
    {"opt.galaxy.wide_21_9", M::game_made},
    {"opt.galaxy.wide_32_9", M::game_made},
    {"opt.newgame.post_warp_start", M::game_made},
    {"opt.newgame.race_picks_0", M::game_made},
    {"opt.newgame.race_picks_15", M::game_made},
    {"opt.newgame.race_picks_20", M::game_made},
    {"opt.newgame.race_picks_25", M::game_made},
    {"opt.newgame.race_picks_30", M::game_made},
    {"opt.newgame.race_picks_5", M::game_made},
    {"opt.newgame.room_for_ships", M::game_made},
    {"opt.research.dearer_late_fields", M::open},
    {"opt.research.keep_surplus", M::open},
    {"opt.research.repeat_each_tech", M::open},
    {"opt.research.repeat_each_tech_half", M::open},
    {"opt.tech.cloak_expires_for_all_players", M::open},
    {"opt.turn.beaten_at_once", M::open},
    {"opt.ui.refit_price_shown", M::open},
    {"opt.view.cloaked_ships_stay_hidden", M::open},
});

bool has(const std::vector<std::string>& ids, std::string_view id) {
    return std::ranges::find(ids, id) != ids.end();
}

// fix.events.monster_news: without the switch nobody notes that an attack was told, so the first turn with it would
// tell the last one once more (Events::monster_slot).
void note_told_attacks(TurnState& state) {
    constexpr int kFirstMonster = 19, kLastMonster = 23, kStateByte = 1, kToldWord = 7;
    for (int k = kFirstMonster; k <= kLastMonster; ++k) {
        if (state.events.u8(k, kStateByte) == ev_run_news && state.events.i16(k, kToldWord) == -1) {
            state.events.w16(k, kToldWord, 0);
        }
    }
}

}  // namespace

RunningMark running_mark(std::string_view id) noexcept {
    const auto at = std::ranges::lower_bound(kMarks, id, {}, &Marked::id);
    return at != kMarks.end() && at->id == id ? at->mark : RunningMark::not_judged;
}

std::string check_running_marks(std::span<const RuleOptionDef> registry) {
    if (!std::ranges::is_sorted(kMarks, std::ranges::less_equal{}, &Marked::id)) {
        return "the marks for a running game are not sorted, or one stands there twice";
    }
    for (const RuleOptionDef& d : registry) {
        if (running_mark(d.id) == RunningMark::not_judged) {
            return std::format("\"{}\" has no mark for a running game: may it change there? (running_rules.cpp)", d.id);
        }
    }
    for (const Marked& m : kMarks) {
        if (find_rule_option(registry, m.id) == nullptr) {
            return std::format("the mark of \"{}\" belongs to no switch", m.id);
        }
    }
    return {};
}

RuleChanges rule_changes(const std::vector<std::string>& before, const std::vector<std::string>& after) {
    RuleChanges out;
    std::ranges::copy_if(after, std::back_inserter(out.on), [&](const std::string& id) { return !has(before, id); });
    std::ranges::copy_if(before, std::back_inserter(out.off), [&](const std::string& id) { return !has(after, id); });
    std::ranges::sort(out.on);
    std::ranges::sort(out.off);
    return out;
}

std::vector<std::string> with_open_ones(std::span<const RuleOptionDef> registry, const std::vector<std::string>& now,
                                        const std::vector<std::string>& preset, MarkOf mark) {
    std::vector<std::string> out;
    for (const RuleOptionDef& d : registry) {
        if (has(mark(d.id) == RunningMark::open ? preset : now, d.id)) {
            out.emplace_back(d.id);
        }
    }
    std::ranges::sort(out);
    return out;
}

void settle_changed_rules(TurnState& state, const TurnRules& rules, const RuleChanges& changes) {
    const auto changed = [&](std::string_view id) { return has(changes.on, id) || has(changes.off, id); };
    if (has(changes.on, "fix.events.monster_news")) {
        note_told_attacks(state);
    }
    // The colonies and the empires hold sums that were made with the old rules.
    if (changed("fix.economy.food_from_production") || changed("fix.economy.job_memory")) {
        constexpr int kGone = 0x24;  // the empire is out of the game
        for (int empire = 0; empire < state.num_players; ++empire) {
            if (state.players.u8(empire, kGone) == 0) {
                recalculate_empire(state, rules, empire);
            }
        }
    }
    // The design slots of the players hold prices: with the rule of one technology at a time the technologies of a
    // field count differently for the size and price of weapons, and a price made with somebody else's technologies
    // stays until it is made again (#1982).
    if (changed("opt.research.repeat_each_tech") || changed("opt.research.repeat_each_tech_half") ||
        has(changes.on, "fix.design.own_prices") || has(changes.on, "fix.design.research_prices")) {
        if (const std::string error = run_design_prices(state, rules); !error.empty()) {
            OPENMOO2_LOG_WARN("sim", "rules changed: the prices of the designs: {}", error);
        }
    }
    // The fleets under way hold a speed and the turns left: with the switch they follow their pilots from now on
    // (#1982).
    if (has(changes.on, "fix.leaders.navigator_at_once")) {
        if (const std::string error =
                run_movement_routine(state, rules, [](Movement& movement) { movement.follow_pilots(); });
            !error.empty()) {
            OPENMOO2_LOG_WARN("sim", "rules changed: the navigators of the fleets under way: {}", error);
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "rules changed in a running game: {} on, {} off", changes.on.size(), changes.off.size());
}

}  // namespace openmoo2::sim
