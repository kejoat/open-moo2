// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Switches on the bug fixes and options chosen for this game, by their ids.
#include "openmoo2/sim/rule_fixes.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"

namespace openmoo2::sim {

namespace {

// Every technology of a field (#1692), at the full or at half the price for the further ones.
bool one_by_one_on(std::span<const std::string> enabled) noexcept {
    return std::ranges::any_of(enabled, [](const std::string& id) {
        return id == "opt.research.repeat_each_tech" || id == "opt.research.repeat_each_tech_half";
    });
}

}  // namespace

void apply_rule_fixes(CombatRules& rules, std::span<const std::string> enabled) noexcept {
    const auto on = [&](std::string_view id) { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); };
    rules.fix_damage_quirks = on("fix.combat.damage_quirks");
    rules.fix_out_of_range_shot = on("fix.combat.out_of_range_reads");
    rules.fix_system_exact_damage = on("fix.combat.system_exact_damage");
    rules.fix_raid_last_system = on("fix.combat.raid_last_system");
    rules.fix_capture_crew = on("fix.combat.capture_crew");
    rules.fix_broken_weapon_fires = on("fix.combat.broken_weapon_fires");
    rules.fix_fled_ship_saved = on("fix.combat.fled_ship_saved");
    rules.fix_initiative_fraction = on("fix.combat.initiative_fraction");
    rules.fix_troop_numbers = on("fix.ui.troop_numbers");
    rules.fixes = damage_fixes_from(enabled);
    rules.fix_ship_numbers = on("fix.ui.ship_numbers");
    rules.fix_captured_on_the_way = on("fix.leaders.captured_on_the_way");
    rules.fix_bombing_loads = on("fix.combat.bombing_loads");
    rules.fix_minefield_winner = on("fix.combat.minefield_winner");
    rules.fix_lost_colony_retreat = on("fix.combat.lost_colony_retreat");
    rules.fix_guardian_must_fall = on("fix.combat.guardian_must_fall");
    rules.fix_monster_news = on("fix.events.monster_news");
    rules.fix_waste_for_all = on("fix.events.waste_for_all");
    rules.computer_destroys_planets = on("opt.combat.computer_destroys_planets");
    rules.distance = on("opt.combat.distance_counts_much_less")   ? DistanceWeight::very_weak
                     : on("opt.combat.distance_counts_less")      ? DistanceWeight::weak
                     : on("opt.combat.distance_counts_more")      ? DistanceWeight::strong
                     : on("opt.combat.distance_counts_much_more") ? DistanceWeight::very_strong
                                                                  : DistanceWeight::as_original;
    rules.officers_help_fighters = on("opt.combat.officers_help_fighters");
    rules.black_hole_tie = on("opt.combat.black_holes_all_lost")        ? BlackHoleTie::all_lost
                           : on("opt.combat.black_holes_defender_lost") ? BlackHoleTie::defender_lost
                                                                        : BlackHoleTie::as_original;
}  // combat rules

void apply_rule_fixes(DesignRules& rules, std::span<const std::string> enabled) noexcept {
    const auto on = [&](std::string_view id) { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); };
    rules.fix_miniaturization_loop = on("fix.design.miniaturization_loop");
    rules.fix_tech_of_player_zero = on("fix.design.tech_of_player_zero");
    rules.fix_fighter_space = on("fix.ai.fighter_space");
    rules.fix_heavy_mount = on("fix.ai.heavy_mount");
    rules.fix_design_rival = on("fix.ai.design_rival");
    rules.fix_largest_class_simple = on("fix.design.largest_class_simple");
    rules.fix_own_prices = on("fix.design.own_prices");
    rules.refit_price_shown = on("opt.ui.refit_price_shown");
    rules.one_by_one = one_by_one_on(enabled);
}

void apply_rule_fixes(ResearchRules& rules, std::span<const std::string> enabled) noexcept {
    const auto on = [&](std::string_view id) { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); };
    rules.fix_chain_self_loop = on("fix.research.chain_self_loop");
    rules.fix_ai_pick_nothing_finishable = on("fix.research.ai_pick_nothing_finishable");
    rules.fix_ai_quirks = on("fix.research.ai_quirks");
    rules.fix_first_turn_points = on("fix.research.first_turn_points");
    rules.fix_repair_tech_offer = on("fix.research.repair_tech_offer");
    rules.fix_repeat_cost_shown = on("fix.ui.repeat_cost_shown");
    rules.fix_research_prices = on("fix.design.research_prices");
    rules.fix_turns_shown = on("fix.ui.research_turns");
    rules.keep_surplus = on("opt.research.keep_surplus");
    rules.repeat_each_tech = one_by_one_on(enabled);
    rules.half_further = on("opt.research.repeat_each_tech_half");
    rules.dearer_late_fields = on("opt.research.dearer_late_fields");
}

void apply_rule_fixes(NewGameRules& rules, std::span<const std::string> enabled) noexcept {
    const auto on = [&](std::string_view id) { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); };
    rules.fix_character_picks = on("fix.ai.character_picks");
}

void apply_rule_fixes(EspionageRules& rules, std::span<const std::string> enabled) noexcept {
    const auto on = [&](std::string_view id) { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); };
    rules.fix_spy_groups = on("fix.ai.spy_groups");
    rules.fix_spy_targets = on("fix.ai.spy_targets");
    rules.fix_spy_hunter = on("fix.leaders.spy_hunter");
    rules.fix_mind_reader_level = on("fix.leaders.mind_reader_level");
}

void apply_rule_fixes(LeaderRules& rules, std::span<const std::string> enabled) noexcept {
    const auto on = [&](std::string_view id) { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); };
    rules.fix_mind_reader_guard = on("fix.leaders.mind_reader_guard");
    rules.words_spy_hunter = on("fix.leaders.spy_hunter");
    rules.words_mind_reader_level = on("fix.leaders.mind_reader_level");
    rules.words_fighters = on("opt.combat.officers_help_fighters");
    rules.fix_navigator_text = on("fix.leaders.navigator_text");
    rules.fix_navigator_at_once = on("fix.leaders.navigator_at_once");
    rules.fix_discovery_first = on("fix.leaders.discovery_first");
    rules.fix_gone_stays_gone = on("fix.leaders.gone_stays_gone");
    rules.fix_only_serving = on("fix.leaders.only_serving");
    rules.fix_no_offers_to_fallen = on("fix.leaders.no_offers_to_fallen");
    rules.fix_traveller_survives = on("fix.leaders.traveller_survives");
}

void apply_rule_fixes(DiplomacyRules& rules, std::span<const std::string> enabled) noexcept {
    const auto on = [&](std::string_view id) { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); };
    rules.fix_outdated_requests = on("fix.diplomacy.outdated_requests");
    rules.fix_exchange_is_yes = on("fix.diplomacy.exchange_is_yes");
    rules.fix_right_names = on("fix.diplomacy.right_names");
    rules.fix_person_anywhere = on("fix.diplomacy.person_after_computer");
    rules.fix_promised_war = on("fix.diplomacy.promised_war");
    rules.small_technologies_less = on("opt.diplomacy.small_technologies_less");
    rules.fix_only_own_goods = on("fix.diplomacy.only_own_goods");
    rules.fix_growth_after_350 = on("fix.diplomacy.growth_after_350");
    rules.fix_counter_overflow = on("fix.diplomacy.counter_overflow");
    rules.fix_relation_overflow = on("fix.diplomacy.relation_overflow");
    rules.fix_spy_truce_pair = on("fix.diplomacy.spy_truce_pair");
    rules.fix_human_exchange_list = on("fix.diplomacy.human_exchange_list");
    rules.fix_demand_dear_tech = on("fix.diplomacy.demand_dear_tech");
    rules.fix_exchange_demanded_tech = on("fix.diplomacy.exchange_demanded_tech");
    rules.fix_secret_attacks = on("fix.ai.secret_attacks");
    rules.fix_revenge_plan = on("fix.ai.revenge_plan");
    rules.fix_plan_owner = on("fix.ai.plan_owner");
    rules.fix_joint_war_price = on("fix.diplomacy.joint_war_price");
    rules.fix_treaty_end_penalty = on("fix.diplomacy.treaty_end_penalty");
}

void apply_rule_fixes(TurnRules& rules, std::span<const std::string> enabled) noexcept {
    const auto on = [&](std::string_view id) { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); };
    apply_rule_fixes(rules.research, enabled);
    apply_rule_fixes(rules.design, enabled);
    rules.ai.fix_colony_worth_flags = on("fix.ai.colony_worth_flags");
    rules.ai.fix_plan_owner = on("fix.ai.plan_owner");
    rules.ai.fix_secret_attacks = on("fix.ai.secret_attacks");
    rules.ai.fix_strong_ships = on("fix.ai.strong_ships");
    rules.ai.fix_settlers_when_behind = on("fix.ai.settlers_when_behind");
    rules.ai.fix_ships_on_order = on("fix.ai.ships_on_order");
    rules.ai.fix_spy_groups = on("fix.ai.spy_groups");
    rules.ai.fix_shortage_as_wealth = on("fix.ai.shortage_as_wealth");
    rules.ai.fix_better_shield = on("fix.ai.better_shield");
    apply_rule_fixes(rules.combat, enabled);
    rules.small.fix_claimed_system_keeps_planets = on("fix.specials.claimed_system_keeps_planets");
    rules.small.fix_repeat_cancel_after_purchase = on("fix.colony.repeat_cancel_after_purchase");
    rules.small.fix_economy_step_first = on("fix.turn.economy_step_first");
    rules.small.beaten_at_once = on("opt.turn.beaten_at_once");
    rules.small.fix_job_memory = on("fix.economy.job_memory");
    rules.small.fix_invader_bomb_arc = on("fix.invaders.bomb_arc");
    // The reported faults of colonies, production and research (#766).
    rules.small.fix_bought_item_locked = on("fix.colony.bought_item_locked");
    rules.small.fix_refit_taken_back = on("fix.colony.refit_taken_back");
    rules.small.fix_settlers_together = on("fix.fleets.settlers_together");
    rules.small.fix_captured_not_relocated = on("fix.fleets.captured_not_relocated");
    rules.economy.fix_turns_after_lost_colony = on("fix.fleets.turns_after_lost_colony");
    rules.small.fix_settlers_lost = on("fix.ui.settlers_lost");
    rules.small.fix_base_needs_place = on("fix.colony.base_needs_place");
    rules.small.fix_foreign_outpost_safe = on("fix.colony.foreign_outpost_safe");
    rules.small.fix_settler_job_check = on("fix.colony.settler_job_check");
    rules.economy.fix_garrison_limit = on("fix.colony.garrison_limit");
    rules.economy.fix_lost_refit_officer = on("fix.colony.lost_refit_officer");
    rules.economy.fix_gone_stays_gone = on("fix.leaders.gone_stays_gone");
    rules.economy.fix_only_serving = on("fix.leaders.only_serving");
    rules.small.fix_points_after_landing = on("fix.ui.points_after_landing");
    rules.economy.fix_food_from_production = on("fix.economy.food_from_production");
    rules.economy.fix_spy_without_room = on("fix.colony.spy_without_room");
    rules.economy.fix_conquered_purchase = on("fix.colony.conquered_purchase");
    rules.economy.repeat_settlement_base = on("opt.colony.repeat_settlement_base");
    rules.small.fix_refit_condition = on("fix.design.refit_condition");
    rules.small.fix_refit_value = on("fix.design.refit_value");
    apply_rule_fixes(rules.endgame, enabled);
    rules.endgame.fix_surrender_technologies = on("fix.diplomacy.surrender_technologies");
    rules.endgame.fix_gone_stays_gone = on("fix.leaders.gone_stays_gone");
    rules.endgame.fix_no_offers_to_fallen = on("fix.leaders.no_offers_to_fallen");
    rules.economy.fix_scrap_count = on("fix.economy.scrap_count");
    rules.small.fix_lone_repeat = on("fix.ui.lone_repeat");
    rules.movement.fix_nebula_mark = on("fix.galaxy.nebula_mark");
    rules.picks_again.fix_owned_price = on("fix.newgame.mutation_choices");
    rules.picks_again.creation_picks = chosen_race_picks(enabled);
    rules.small.fix_relocate_all = on("fix.ui.relocate_unexplored");
    // The reported faults of leaders and events (#652, #811 to #830).
    apply_rule_fixes(rules.espionage, enabled);
    apply_rule_fixes(rules.leaders, enabled);
    apply_rule_fixes(rules.diplomacy, enabled);
    rules.events.fix_diplomatic_events = on("fix.events.diplomatic_events");
    rules.events.fix_pirate_loot = on("fix.events.pirate_loot");
    rules.events.fix_supernova_no_research = on("fix.events.supernova_no_research");
    rules.events.fix_finished_events = on("fix.events.finished_stays_finished");
    rules.events.fix_new_owner = on("fix.events.new_owner");
    rules.events.fix_flux_test = on("fix.events.flux_test");
    rules.events.fix_traveller_survives = on("fix.leaders.traveller_survives");
    rules.events.fix_monster_news = on("fix.events.monster_news");
    // With the second rule every breakthrough leaves an empire without a field until it chooses again (#1692).
    rules.events.fix_no_research_field = on("fix.events.no_research_field") || one_by_one_on(enabled);
    rules.events.research_comes_first = on("fix.turn.economy_step_first");
    rules.events.come_again = on("opt.events.come_again");
    rules.events.fix_order_of_people = on("fix.turn.order_of_people");
    rules.events.fix_large_empires = on("fix.events.large_empires");
    rules.small.invaders.fix_large_empires = on("fix.events.large_empires");
    rules.small.invaders.fix_counts_less = on("fix.invaders.counts_less");
    rules.small.invaders.fix_waves_go_on = on("fix.invaders.waves_go_on");
    rules.movement.fix_monster_leaves_once = on("fix.events.monster_leaves_once");
    rules.small.fix_guardian_technologies = on("fix.ui.guardian_technologies");
    rules.small.fix_artifact_technologies = on("fix.ui.artifact_technologies");
    rules.council.no_orion = on("opt.galaxy.no_orion");
    rules.council.as_early_as_usual = on("opt.council.as_early_as_usual");
    rules.council.fix_memory_counts_for = on("fix.diplomacy.council_memory");
    OPENMOO2_LOG_DEBUG("sim", "rule fixes: {} fix and option ids applied to the turn rules", enabled.size());
}

void use_whole_numbers(TurnRules& rules) noexcept {
    rules.events.whole_numbers = true;
    rules.council.whole_numbers = true;
    rules.research.whole_numbers = true;
    rules.combat.whole_numbers = true;
    rules.ai.whole_numbers = true;
    rules.endgame.whole_numbers = true;
    rules.leaders.no_home_no_shortcut = true;
    rules.ai.no_home_builds_capital = true;
}

void apply_rule_fixes(EndgameRules& rules, std::span<const std::string> enabled) noexcept {
    const auto on = [&](std::string_view id) { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); };
    rules.no_orion = on("opt.galaxy.no_orion");
}

}  // namespace openmoo2::sim
