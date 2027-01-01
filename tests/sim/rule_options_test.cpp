// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The rule option registry, presets and validation (#165, #156, docs/design/rule-options.md).
#include "openmoo2/sim/rule_options.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "openmoo2/sim/custom_race.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// A test registry with implemented options: the built-in one is all stubs.
constexpr RuleOptionDef kA{"fix.area.a", RuleOptionKind::fix, true, true, "A", "A-de", "help a", "Hilfe a"};
// Made-up options of both kinds, with and without a gameplay change.
constexpr RuleOptionDef kB{"fix.area.b", RuleOptionKind::fix, false, true, "B", "B-de", "help b", "Hilfe b"};
constexpr RuleOptionDef kC{"opt.area.c", RuleOptionKind::opt, true, true, "C", "C-de", "help c", "Hilfe c"};
constexpr RuleOptionDef kD{"opt.area.d", RuleOptionKind::opt, true, false, "D", "D-de", "help d", "Hilfe d"};  // stub
constexpr std::array<RuleOptionDef, 4> kTest{kA, kB, kC, kD};

}  // namespace

TEST_CASE("rule options: the built-in registry is well formed and has no stubs", "[sim][rules]") {
    const auto reg = rule_option_registry();
    CHECK(check_registry(reg).empty());
    CHECK(reg.size() >= 30);
    const std::vector<std::string> recommended_fixes{"fix.colony.base_needs_place",
                                                     "fix.colony.bought_item_locked",
                                                     "fix.colony.repeat_cancel_after_purchase",
                                                     "fix.colony.settler_job_check",
                                                     "fix.combat.battle_signs",
                                                     "fix.combat.immobile_ship_end",
                                                     "fix.combat.out_of_range_reads",
                                                     "fix.design.miniaturization_loop",
                                                     "fix.design.refit_condition",
                                                     "fix.diplomacy.spy_truce_pair",
                                                     "fix.events.finished_stays_finished",
                                                     "fix.events.monster_news",
                                                     "fix.events.pirate_loot",
                                                     "fix.fleets.chain_bounds",
                                                     "fix.fleets.consumed_ship_revive",
                                                     "fix.fleets.settlers_together",
                                                     "fix.leaders.captured_on_the_way",
                                                     "fix.leaders.discovery_first",
                                                     "fix.leaders.navigator_text",
                                                     "fix.newgame.mutation_choices",
                                                     "fix.popup.colony_numbers",
                                                     "fix.popup.colony_ship_count",
                                                     "fix.popup.freighter_box",
                                                     "fix.research.ai_pick_nothing_finishable",
                                                     "fix.research.chain_self_loop",
                                                     "fix.specials.claimed_system_keeps_planets",
                                                     "fix.ui.battle_report_names",
                                                     "fix.ui.captured_label",
                                                     "fix.ui.fleet_scroll_bar",
                                                     "fix.ui.guardian_technologies",
                                                     "fix.ui.hidden_ship_counts",
                                                     "fix.ui.last_race_text",
                                                     "fix.ui.list_put_back",
                                                     "fix.ui.load_list_month",
                                                     "fix.ui.load_slot_number",
                                                     "fix.ui.lone_repeat",
                                                     "fix.ui.map_stays",
                                                     "fix.ui.message_to_colony",
                                                     "fix.ui.modem_info_button_disabled",
                                                     "fix.ui.no_false_vesa_message",
                                                     "fix.ui.no_last_race_button_multiplayer",
                                                     "fix.ui.no_transport_text",
                                                     "fix.ui.panel_after_order",
                                                     "fix.ui.panel_place",
                                                     "fix.ui.planet_numbers",
                                                     "fix.ui.planets_both_ships",
                                                     "fix.ui.planets_send_choice",
                                                     "fix.ui.points_after_landing",
                                                     "fix.ui.queue_moves",
                                                     "fix.ui.race_selection_custom_button",
                                                     "fix.ui.race_traits_all",
                                                     "fix.ui.redraw_bounds_checks",
                                                     "fix.ui.refused_boarding_list",
                                                     "fix.ui.relocate_unexplored",
                                                     "fix.ui.repeat_cost_shown",
                                                     "fix.ui.research_turns",
                                                     "fix.ui.right_button_after_load",
                                                     "fix.ui.score_icons",
                                                     "fix.ui.scrap_message",
                                                     "fix.ui.serious_reports",
                                                     "fix.ui.settlers_lost",
                                                     "fix.ui.ship_numbers",
                                                     "fix.ui.spy_points",
                                                     "fix.ui.star_and_planet_icons",
                                                     "fix.ui.system_question_side",
                                                     "fix.ui.trip_report",
                                                     "fix.ui.troop_numbers",
                                                     "fix.ui.unexplored_star_name",
                                                     "fix.ui.unseen_guard",
                                                     "fix.ui.values_in_sentences"};
    // Remake "Recommended" = every fix; those that change the results of play are not
    // Classic "Recommended" (they change the results of every game) but are in "All".
    const std::vector<std::string> implemented_fixes{"fix.ai.better_shield",
                                                     "fix.ai.character_picks",
                                                     "fix.ai.colony_worth_flags",
                                                     "fix.ai.design_rival",
                                                     "fix.ai.fighter_space",
                                                     "fix.ai.heavy_mount",
                                                     "fix.ai.plan_owner",
                                                     "fix.ai.revenge_plan",
                                                     "fix.ai.secret_attacks",
                                                     "fix.ai.settlers_when_behind",
                                                     "fix.ai.ships_on_order",
                                                     "fix.ai.shortage_as_wealth",
                                                     "fix.ai.spy_groups",
                                                     "fix.ai.spy_targets",
                                                     "fix.ai.strong_ships",
                                                     "fix.colony.base_needs_place",
                                                     "fix.colony.bought_item_locked",
                                                     "fix.colony.conquered_purchase",
                                                     "fix.colony.foreign_outpost_safe",
                                                     "fix.colony.garrison_limit",
                                                     "fix.colony.lost_refit_officer",
                                                     "fix.colony.refit_taken_back",
                                                     "fix.colony.repeat_cancel_after_purchase",
                                                     "fix.colony.settler_job_check",
                                                     "fix.colony.spy_without_room",
                                                     "fix.combat.battle_signs",
                                                     "fix.combat.black_hole_retreat",
                                                     "fix.combat.board_once",
                                                     "fix.combat.bombing_loads",
                                                     "fix.combat.broken_cloak",
                                                     "fix.combat.broken_weapon_fires",
                                                     "fix.combat.capture_crew",
                                                     "fix.combat.captured_carrier_fighters",
                                                     "fix.combat.captured_retreat",
                                                     "fix.combat.captured_ship_rests",
                                                     "fix.combat.damage_quirks",
                                                     "fix.combat.defence_range_at_moment",
                                                     "fix.combat.explosion_draws",
                                                     "fix.combat.fast_ships_without_drive",
                                                     "fix.combat.fighter_aim_point",
                                                     "fix.combat.fighter_beam_maximum",
                                                     "fix.combat.fighters_own_target",
                                                     "fix.combat.fighters_reload",
                                                     "fix.combat.fled_ship_saved",
                                                     "fix.combat.frozen_ship_out",
                                                     "fix.combat.guardian_must_fall",
                                                     "fix.combat.hidden_ship_untouchable",
                                                     "fix.combat.immobile_ship_end",
                                                     "fix.combat.initiative_fraction",
                                                     "fix.combat.jump_breaks_beam",
                                                     "fix.combat.jump_reach",
                                                     "fix.combat.keep_target",
                                                     "fix.combat.last_ship_ends_turn",
                                                     "fix.combat.lost_colony_retreat",
                                                     "fix.combat.minefield_winner",
                                                     "fix.combat.missile_field_share",
                                                     "fix.combat.modes_hold_fire",
                                                     "fix.combat.out_of_range_reads",
                                                     "fix.combat.planet_range",
                                                     "fix.combat.point_defence_off",
                                                     "fix.combat.raid_last_system",
                                                     "fix.combat.repaired_parts_work",
                                                     "fix.combat.screen_independent_rules",
                                                     "fix.combat.ship_without_shots",
                                                     "fix.combat.ships_on_the_map",
                                                     "fix.combat.sphere_reach",
                                                     "fix.combat.strong_volleys",
                                                     "fix.combat.system_exact_damage",
                                                     "fix.combat.turn_missile_warning",
                                                     "fix.design.largest_class_simple",
                                                     "fix.design.miniaturization_loop",
                                                     "fix.design.own_prices",
                                                     "fix.design.refit_condition",
                                                     "fix.design.refit_value",
                                                     "fix.design.research_prices",
                                                     "fix.design.tech_of_player_zero",
                                                     "fix.diplomacy.council_memory",
                                                     "fix.diplomacy.counter_overflow",
                                                     "fix.diplomacy.demand_dear_tech",
                                                     "fix.diplomacy.exchange_demanded_tech",
                                                     "fix.diplomacy.exchange_is_yes",
                                                     "fix.diplomacy.growth_after_350",
                                                     "fix.diplomacy.human_exchange_list",
                                                     "fix.diplomacy.joint_war_price",
                                                     "fix.diplomacy.only_own_goods",
                                                     "fix.diplomacy.outdated_requests",
                                                     "fix.diplomacy.person_after_computer",
                                                     "fix.diplomacy.promised_war",
                                                     "fix.diplomacy.relation_overflow",
                                                     "fix.diplomacy.right_names",
                                                     "fix.diplomacy.spy_truce_pair",
                                                     "fix.diplomacy.surrender_technologies",
                                                     "fix.diplomacy.treaty_end_penalty",
                                                     "fix.economy.food_from_production",
                                                     "fix.economy.job_memory",
                                                     "fix.economy.scrap_count",
                                                     "fix.events.arrival_without_zoom",
                                                     "fix.events.diplomatic_events",
                                                     "fix.events.finished_stays_finished",
                                                     "fix.events.flux_test",
                                                     "fix.events.large_empires",
                                                     "fix.events.monster_end_told",
                                                     "fix.events.monster_leaves_once",
                                                     "fix.events.monster_news",
                                                     "fix.events.new_owner",
                                                     "fix.events.no_research_field",
                                                     "fix.events.pirate_loot",
                                                     "fix.events.supernova_no_research",
                                                     "fix.events.waste_for_all",
                                                     "fix.fleets.captured_not_relocated",
                                                     "fix.fleets.chain_bounds",
                                                     "fix.fleets.consumed_ship_revive",
                                                     "fix.fleets.settlers_together",
                                                     "fix.fleets.turns_after_lost_colony",
                                                     "fix.galaxy.generator_quirks",
                                                     "fix.galaxy.home_planet_minimum",
                                                     "fix.galaxy.lone_wormhole",
                                                     "fix.galaxy.nebula_kind_repeat",
                                                     "fix.galaxy.nebula_mark",
                                                     "fix.galaxy.neighbour_promise",
                                                     "fix.invaders.bomb_arc",
                                                     "fix.invaders.counts_less",
                                                     "fix.invaders.home_fighters",
                                                     "fix.invaders.tables_in_save",
                                                     "fix.invaders.waves_go_on",
                                                     "fix.leaders.captured_on_the_way",
                                                     "fix.leaders.discovery_first",
                                                     "fix.leaders.gone_stays_gone",
                                                     "fix.leaders.mind_reader_guard",
                                                     "fix.leaders.mind_reader_level",
                                                     "fix.leaders.navigator_at_once",
                                                     "fix.leaders.navigator_text",
                                                     "fix.leaders.no_offers_to_fallen",
                                                     "fix.leaders.only_serving",
                                                     "fix.leaders.spy_hunter",
                                                     "fix.leaders.traveller_survives",
                                                     "fix.newgame.advanced_start_lists",
                                                     "fix.newgame.mutation_choices",
                                                     "fix.popup.colony_numbers",
                                                     "fix.popup.colony_ship_count",
                                                     "fix.popup.freighter_box",
                                                     "fix.research.ai_pick_nothing_finishable",
                                                     "fix.research.ai_quirks",
                                                     "fix.research.chain_self_loop",
                                                     "fix.research.first_turn_points",
                                                     "fix.research.repair_tech_offer",
                                                     "fix.specials.claimed_system_keeps_planets",
                                                     "fix.turn.economy_step_first",
                                                     "fix.turn.order_of_people",
                                                     "fix.ui.artifact_technologies",
                                                     "fix.ui.battle_report_names",
                                                     "fix.ui.build_time",
                                                     "fix.ui.captured_label",
                                                     "fix.ui.fleet_scroll_bar",
                                                     "fix.ui.guardian_technologies",
                                                     "fix.ui.hidden_ship_counts",
                                                     "fix.ui.last_race_text",
                                                     "fix.ui.list_put_back",
                                                     "fix.ui.load_list_month",
                                                     "fix.ui.load_slot_number",
                                                     "fix.ui.lone_repeat",
                                                     "fix.ui.map_stays",
                                                     "fix.ui.message_to_colony",
                                                     "fix.ui.modem_info_button_disabled",
                                                     "fix.ui.no_false_vesa_message",
                                                     "fix.ui.no_last_race_button_multiplayer",
                                                     "fix.ui.no_transport_text",
                                                     "fix.ui.panel_after_order",
                                                     "fix.ui.panel_place",
                                                     "fix.ui.planet_numbers",
                                                     "fix.ui.planets_both_ships",
                                                     "fix.ui.planets_send_choice",
                                                     "fix.ui.points_after_landing",
                                                     "fix.ui.queue_moves",
                                                     "fix.ui.race_selection_custom_button",
                                                     "fix.ui.race_traits_all",
                                                     "fix.ui.redraw_bounds_checks",
                                                     "fix.ui.refused_boarding_list",
                                                     "fix.ui.relocate_unexplored",
                                                     "fix.ui.repeat_cost_shown",
                                                     "fix.ui.research_turns",
                                                     "fix.ui.right_button_after_load",
                                                     "fix.ui.score_icons",
                                                     "fix.ui.scrap_message",
                                                     "fix.ui.serious_reports",
                                                     "fix.ui.settlers_lost",
                                                     "fix.ui.ship_numbers",
                                                     "fix.ui.spy_points",
                                                     "fix.ui.star_and_planet_icons",
                                                     "fix.ui.system_question_side",
                                                     "fix.ui.trip_report",
                                                     "fix.ui.troop_numbers",
                                                     "fix.ui.unexplored_star_name",
                                                     "fix.ui.unseen_guard",
                                                     "fix.ui.values_in_sentences"};
    // ... and the one rule change the owner wants on (open-decisions 0.1 item 3), and a line in a window (#776).
    std::vector<std::string> remake_recommended = implemented_fixes;
    // Held back: with this fix the computer players ended with fewer colonies (#773). In no "Recommended", but
    // selectable.
    std::erase(remake_recommended, "fix.colony.garrison_limit");
    std::erase(remake_recommended, "fix.ai.ships_on_order");
    // So is this one: it changes the game, the owner wants it off (#1062). Classic "Recommended" does not have it
    // either.
    std::erase(remake_recommended, "fix.colony.foreign_outpost_safe");
    CHECK(held_back("fix.ai.ships_on_order"));
    CHECK(held_back("fix.colony.foreign_outpost_safe"));
    CHECK_FALSE(find_rule_option(reg, "fix.colony.foreign_outpost_safe")->recommended);
    CHECK(held_back("fix.colony.garrison_limit"));
    std::erase(remake_recommended, "fix.combat.bombing_loads");
    CHECK(held_back("fix.combat.bombing_loads"));
    CHECK_FALSE(held_back("fix.combat.keep_target"));  // on in new games of the Remake (#2299, S180), not in Classic
    CHECK_FALSE(find_rule_option(reg, "fix.combat.keep_target")->recommended);
    std::erase(remake_recommended, "fix.events.monster_leaves_once");
    CHECK(held_back("fix.events.monster_leaves_once"));
    std::erase(remake_recommended, "fix.invaders.home_fighters");  // the last battle gets harder (#739, S136)
    CHECK(held_back("fix.invaders.home_fighters"));
    CHECK_FALSE(find_rule_option(reg, "fix.invaders.home_fighters")->recommended);
    CHECK(validate_rule_options(reg, RuleMode::classic, {"fix.invaders.home_fighters"}));
    // The owner wants these on in new games of the Remake, and Classic as the original (S177, S178, S203).
    for (const char* id :
         {"fix.ai.plan_owner", "fix.ai.revenge_plan", "fix.diplomacy.council_memory", "fix.invaders.waves_go_on"}) {
        CAPTURE(id);
        CHECK_FALSE(held_back(id));
        CHECK_FALSE(find_rule_option(reg, id)->recommended);
        CHECK(std::ranges::find(remake_recommended, id) != remake_recommended.end());
    }
    CHECK_FALSE(held_back("fix.colony.base_needs_place"));
    // A repair of what only Classic does (#1233): the Remake neither offers nor takes it.
    constexpr const char* kZoom = "fix.events.arrival_without_zoom";
    std::erase(remake_recommended, kZoom);
    CHECK(classic_only(kZoom));
    CHECK(available_in(*find_rule_option(reg, kZoom), RuleMode::classic));
    CHECK_FALSE(available_in(*find_rule_option(reg, kZoom), RuleMode::remake));
    CHECK_FALSE(find_rule_option(reg, kZoom)->recommended);
    // The help of a repair that is held back says so, and no other help says it (#2098).
    for (const auto& d : reg) {
        CAPTURE(d.id);
        CHECK((d.help_en.find("ecommended") != std::string_view::npos) == held_back(d.id));
        CHECK((d.help_de.find("mpfohlen") != std::string_view::npos) == held_back(d.id));
    }
    remake_recommended.emplace_back("opt.combat.special_destroys_with_initiative");
    remake_recommended.emplace_back("opt.newgame.room_for_ships");  // more ships in large games (S152)
    remake_recommended.emplace_back("opt.ui.refit_price_shown");
    remake_recommended.emplace_back("opt.council.as_early_as_usual");  // more stars, no later council (#1430, S160)
    remake_recommended.emplace_back("opt.events.come_again");    // random events more than once in a game (#1284, S151)
    remake_recommended.emplace_back("opt.turn.beaten_at_once");  // out in the turn the last colony is lost (#2004)
    remake_recommended.emplace_back("opt.colony.repeat_settlement_base");  // until the star is full (#2282)
    std::sort(remake_recommended.begin(), remake_recommended.end());
    for (const auto& d : reg) {
        const bool listed =
            std::find(implemented_fixes.begin(), implemented_fixes.end(), d.id) != implemented_fixes.end();
        // Every entry does something: no stub is left (#228, #239).
        CHECK(d.implemented);
        CHECK((listed || d.id.starts_with("opt.")));
    }
    for (const RuleMode m : {RuleMode::classic, RuleMode::remake}) {
        CHECK(preset_options(reg, m, RulePreset::none).empty());
        // Classic "Recommended": the fixes without a gameplay change; Remake "Recommended": every implemented fix that
        // is not held back and the options above.
        CHECK(preset_options(reg, m, RulePreset::recommended) ==
              (m == RuleMode::classic ? recommended_fixes : remake_recommended));
        CHECK(validate_rule_options(reg, m, implemented_fixes));
    }
    CHECK(preset_options(reg, RuleMode::classic, RulePreset::all) == implemented_fixes);
    // The map generator options are game setup, not enhancements: in no preset, but selectable in Remake only.
    const auto gal = validate_rule_options(reg, RuleMode::remake, {"opt.galaxy.no_orion", "opt.galaxy.no_wormholes"});
    REQUIRE(gal);
    CHECK(detect_preset(reg, RuleMode::remake, *gal) == RulePreset::custom);
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.galaxy.no_orion"}));
    // opt.view.cloaked_ships_stay_hidden: an optional Remake rule change, off by default (in no preset).
    CHECK(validate_rule_options(reg, RuleMode::remake, {"opt.view.cloaked_ships_stay_hidden"}));
    CHECK(find_rule_option(reg, "opt.view.cloaked_ships_stay_hidden")->recommended == false);
    // Ships on AUTO may give a battle up (#707): Remake only, off by default.
    CHECK(validate_rule_options(reg, RuleMode::remake, {"opt.combat.auto_may_retreat"}));
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.combat.auto_may_retreat"}));
    // Research beyond a breakthrough is kept (#706): Remake only, off by default.
    CHECK(validate_rule_options(reg, RuleMode::remake, {"opt.research.keep_surplus"}));
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.research.keep_surplus"}));
    CHECK(find_rule_option(reg, "opt.research.keep_surplus")->recommended == false);
    // Dearer repeatable technologies (#1016): the same.
    CHECK(validate_rule_options(reg, RuleMode::remake, {"opt.research.dearer_late_fields"}));
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.research.dearer_late_fields"}));
    CHECK(find_rule_option(reg, "opt.research.dearer_late_fields")->recommended == false);
    // Random events can come again (#1284): Remake only, on in new games.
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.events.come_again"}));
    // Out of the game in the turn the last colony is lost (#2004): Classic keeps the original's order in every case.
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.turn.beaten_at_once"}));
    CHECK(sanitize_rule_options(reg, RuleMode::classic, {"opt.turn.beaten_at_once"}).empty());
    // Settlement bases on repeat (#2282): Remake only, on in new games; Classic builds one, as the original.
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.colony.repeat_settlement_base"}));
    CHECK(sanitize_rule_options(reg, RuleMode::classic, {"opt.colony.repeat_settlement_base"}).empty());
    // Small technologies count less in diplomacy (S181): Remake only, off, in no preset.
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.diplomacy.small_technologies_less"}));
    CHECK(validate_rule_options(reg, RuleMode::remake, {"opt.diplomacy.small_technologies_less"}));
    CHECK_FALSE(find_rule_option(reg, "opt.diplomacy.small_technologies_less")->recommended);
    CHECK(sanitize_rule_options(reg, RuleMode::classic, {"opt.diplomacy.small_technologies_less"}).empty());
    // The council in galaxies with more stars (S160): Remake only, on in new games.
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.council.as_early_as_usual"}));
    // Planets that computer players destroy (S161): Remake only, off.
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.combat.computer_destroys_planets"}));
    CHECK(validate_rule_options(reg, RuleMode::remake, {"opt.combat.computer_destroys_planets"}));
    CHECK_FALSE(find_rule_option(reg, "opt.combat.computer_destroys_planets")->recommended);
    CHECK(sanitize_rule_options(reg, RuleMode::classic, {"opt.events.come_again"}).empty());
    // Ship initiative (#940): the player's choice for each Remake game, off unless he takes it; in Classic a setting.
    REQUIRE(find_rule_option(reg, "opt.combat.ship_initiative") != nullptr);
    CHECK(kShipInitiativeRule == "opt.combat.ship_initiative");
    CHECK_FALSE(find_rule_option(reg, kShipInitiativeRule)->recommended);
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {std::string{kShipInitiativeRule}}));
    // Distance, black holes, officers and fighters (#731, #756, #760): Remake only, off by default.
    for (const char* id :
         {"opt.combat.distance_counts_more", "opt.combat.distance_counts_less", "opt.combat.distance_counts_much_less",
          "opt.combat.distance_counts_much_more", "opt.combat.black_holes_all_lost",
          "opt.combat.black_holes_defender_lost", "opt.combat.officers_help_fighters"}) {
        CAPTURE(id);
        CHECK(validate_rule_options(reg, RuleMode::remake, {id}));
        CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {id}));
        CHECK(sanitize_rule_options(reg, RuleMode::classic, {id}).empty());
        CHECK_FALSE(find_rule_option(reg, id)->recommended);
    }
    // The two changes of battles with ship initiative (docs/re/tactical-ai.md section 18).
    CHECK(validate_rule_options(
        reg, RuleMode::remake,
        {"opt.combat.special_destroys_with_initiative", "opt.tech.cloak_expires_for_all_players"}));
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.combat.special_destroys_with_initiative"}));
    CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {"opt.tech.cloak_expires_for_all_players"}));
    // A switch without any effect is not offered (#239): entries whose bug no game can reach are gone.
    for (const char* gone : {"fix.combat.zero_hp_stack", "fix.movement.endless_trip", "fix.events.victim_none"}) {
        CHECK(find_rule_option(reg, gone) == nullptr);
    }
    // Rule changes are not offered in Classic.
    CHECK(validate_rule_options(reg, RuleMode::classic, {"opt.view.cloaked_ships_stay_hidden"})
              .error()
              .find("not offered in Classic") != std::string::npos);
}

TEST_CASE("rule options: a remembered choice keeps what can still be enabled", "[sim][rules]") {
    const std::span<const RuleOptionDef> reg{kTest};
    std::size_t dropped = 99;
    // Known ids stay (sorted, once); unknown, stub and wrong-mode ids go.
    const auto kept = sanitize_rule_options(
        reg, RuleMode::classic, {"opt.area.c", "fix.area.b", "fix.nope.x", "fix.area.a", "fix.area.b", "opt.area.d"},
        &dropped);
    CHECK(kept == std::vector<std::string>{"fix.area.a", "fix.area.b"});
    CHECK(dropped == 3);
    CHECK(sanitize_rule_options(reg, RuleMode::remake, {"opt.area.c"}) == std::vector<std::string>{"opt.area.c"});
    CHECK(sanitize_rule_options(reg, RuleMode::remake, {}).empty());
}

TEST_CASE("rule options: registry checks catch bad entries", "[sim][rules]") {
    constexpr std::array<RuleOptionDef, 2> unsorted{kB, kA};
    CHECK(check_registry(unsorted).find("not sorted") != std::string::npos);
    constexpr RuleOptionDef wrong{"opt.area.x", RuleOptionKind::fix, false, true, "X", "X", "x", "x"};
    constexpr std::array<RuleOptionDef, 1> bad_kind{wrong};
    CHECK(check_registry(bad_kind).find("id syntax") != std::string::npos);
    constexpr RuleOptionDef notext{"fix.area.x", RuleOptionKind::fix, false, true, "X", "", "x", "x"};
    constexpr std::array<RuleOptionDef, 1> no_text{notext};
    CHECK(check_registry(no_text).find("lacks") != std::string::npos);
}

TEST_CASE("rule options: Classic presets", "[sim][rules]") {
    const std::span<const RuleOptionDef> reg{kTest};
    CHECK(preset_options(reg, RuleMode::classic, RulePreset::none).empty());
    CHECK(preset_options(reg, RuleMode::classic, RulePreset::all) ==
          std::vector<std::string>{"fix.area.a", "fix.area.b"});
    CHECK(preset_options(reg, RuleMode::classic, RulePreset::recommended) == std::vector<std::string>{"fix.area.a"});
    CHECK(default_preset(RuleMode::classic) == RulePreset::recommended);
    CHECK(detect_preset(reg, RuleMode::classic, {}) == RulePreset::none);
    CHECK(detect_preset(reg, RuleMode::classic, {"fix.area.a"}) == RulePreset::recommended);
    CHECK(detect_preset(reg, RuleMode::classic, {"fix.area.b", "fix.area.a"}) == RulePreset::all);
    CHECK(detect_preset(reg, RuleMode::classic, {"fix.area.b"}) == RulePreset::custom);
}

TEST_CASE("rule options: Remake presets", "[sim][rules]") {
    const std::span<const RuleOptionDef> reg{kTest};
    // Remake Recommended = every implemented option (fixes and rule changes), the owner has removed none.
    CHECK(preset_options(reg, RuleMode::remake, RulePreset::recommended) ==
          std::vector<std::string>{"fix.area.a", "fix.area.b", "opt.area.c"});
    CHECK(preset_options(reg, RuleMode::remake, RulePreset::none).empty());
    CHECK(detect_preset(reg, RuleMode::remake, {"fix.area.a", "fix.area.b", "opt.area.c"}) == RulePreset::recommended);
    CHECK(detect_preset(reg, RuleMode::remake, {"opt.area.c"}) == RulePreset::custom);
    CHECK(detect_preset(reg, RuleMode::remake, {}) == RulePreset::none);
}

TEST_CASE("rule options: validation", "[sim][rules]") {
    const std::span<const RuleOptionDef> reg{kTest};
    const auto ok = validate_rule_options(reg, RuleMode::remake, {"opt.area.c", "fix.area.a"});
    REQUIRE(ok);
    CHECK(*ok == std::vector<std::string>{"fix.area.a", "opt.area.c"});  // sorted
    const auto classic_opt = validate_rule_options(reg, RuleMode::classic, {"opt.area.c"});
    REQUIRE_FALSE(classic_opt);
    CHECK(classic_opt.error().find("not offered in Classic") != std::string::npos);
    CHECK(validate_rule_options(reg, RuleMode::remake, {"fix.nope.x"}).error().find("unknown") != std::string::npos);
    CHECK(validate_rule_options(reg, RuleMode::remake, {"fix.area.a", "fix.area.a"}).error().find("twice") !=
          std::string::npos);
    CHECK(validate_rule_options(reg, RuleMode::remake, {"opt.area.d"}).error().find("not implemented") !=
          std::string::npos);
    CHECK(validate_rule_options(reg, RuleMode::classic, {}));
}

TEST_CASE("rule options: modified rules", "[sim][rules]") {
    CHECK_FALSE(rules_modified({}));
    CHECK(rules_modified({"fix.area.a"}));
}

TEST_CASE("rule options: the effect of the distance has five steps on one line (#1699)", "[options]") {
    const auto reg = rule_option_registry();
    const RuleChoice* const choice = rule_choice_of("opt.combat.distance_counts_more");
    REQUIRE(choice != nullptr);
    REQUIRE(choice->ways.size() == 5);
    CHECK(choice->ways[1].id == "opt.combat.distance_counts_more");  // the option of before stands for the line
    std::vector<std::string> on;
    std::vector<std::string_view> names;
    for (std::size_t click = 0; click < 5; ++click) {
        names.push_back(choice->ways[rule_choice_way(*choice, on)].name_en);
        CHECK(on.size() == (click == 0 ? 0 : 1));
        CHECK(validate_rule_options(reg, RuleMode::remake, on));
        set_rule_choice(on, *choice, (rule_choice_way(*choice, on) + 1) % choice->ways.size());
    }
    CHECK(names == std::vector<std::string_view>{"normal", "strong", "very strong", "very weak", "weak"});
    CHECK(on.empty());  // round again: the original's way
    CHECK(std::ranges::count_if(
              reg, [&](const RuleOptionDef& d) { return rule_choice_of(d.id) == choice && has_rule_line(d); }) == 1);
}

TEST_CASE("rule options: a setting of the galaxy is one line, its old steps keep their meaning (#1693 to #1698)",
          "[options]") {
    const auto reg = rule_option_registry();
    for (const GalaxySetting& s : galaxy_settings()) {
        INFO(s.name_en);
        int lines = 0;
        for (std::size_t k = 0; k < s.count; ++k) {
            CHECK_FALSE(s.steps.at(k).name_en.empty());
            CHECK_FALSE(s.steps.at(k).name_de.empty());
            if (k == s.original()) {
                continue;
            }
            const RuleOptionDef* const def = find_rule_option(reg, s.steps.at(k).id);
            REQUIRE(def != nullptr);
            CHECK(def->implemented);
            CHECK_FALSE(def->recommended);  // in no preset
            CHECK_FALSE(available_in(*def, RuleMode::classic));
            CHECK_FALSE(validate_rule_options(reg, RuleMode::classic, {std::string{def->id}}));
            lines += has_rule_line(*def) ? 1 : 0;
        }
        CHECK(lines == 1);
        for (const auto& text : {s.name_en, s.name_de, s.help_en, s.help_de, s.line_en, s.line_de}) {
            CHECK_FALSE(text.empty());
        }
    }
    // What settings, saves, recordings, campaigns and mods of before may name.
    const auto step = [](std::string_view id) {
        const GalaxySetting& s = *galaxy_setting_of(id);
        return s.steps.at(galaxy_setting_step(s, {std::string{id}})).name_en;
    };
    CHECK(step("opt.galaxy.fewer_planets") == "fewer");
    CHECK(step("opt.galaxy.more_planets") == "more");
    CHECK(step("opt.galaxy.fewer_specials") == "fewer");
    CHECK(step("opt.galaxy.more_specials") == "more");
    CHECK(step("opt.galaxy.more_space_monsters") == "more");
    CHECK(step("opt.galaxy.no_space_monsters") == "on");
    CHECK(step("opt.galaxy.half_more_stars") == "1.5");
    CHECK(step("opt.galaxy.double_stars") == "2");
    CHECK(step("opt.galaxy.triple_stars") == "3");
    CHECK(step("opt.galaxy.wide") == "16:9");
    CHECK(step("opt.galaxy.wide_32_9") == "32:9");
}

TEST_CASE("rule options: a rule with three ways is one choice (#756)", "[options]") {
    const auto reg = rule_option_registry();
    const std::string all = "opt.combat.black_holes_all_lost", defender = "opt.combat.black_holes_defender_lost";
    for (const RuleChoice& c : rule_choices()) {
        CHECK(c.ways.front().id.empty());  // the original's way
        for (const auto& text : {c.name_en, c.name_de, c.help_en, c.help_de}) {
            CHECK_FALSE(text.empty());
        }
        for (std::size_t k = 1; k < c.ways.size(); ++k) {
            const RuleOptionDef* const d = find_rule_option(reg, c.ways[k].id);
            REQUIRE(d != nullptr);
            CHECK(d->kind == RuleOptionKind::opt);  // never offered in Classic
            CHECK(rule_choice_of(d->id) == &c);
        }
    }
    // The explanation calls the original's way by the name the row shows.
    const RuleChoice* const each = rule_choice_of("opt.research.repeat_each_tech");
    REQUIRE(each != nullptr);
    CHECK(each->help_en.starts_with("Off, as in the original:"));
    CHECK(each->help_de.starts_with("Aus, wie im Original:"));
    const RuleChoice* const choice = rule_choice_of(all);
    REQUIRE(choice != nullptr);
    CHECK(rule_choice_of("") == nullptr);
    CHECK(rule_choice_of("opt.combat.one_shot_each") == nullptr);
    CHECK(exclude_each_other(all, defender));
    CHECK_FALSE(exclude_each_other(all, all));
    CHECK_FALSE(exclude_each_other(all, "opt.combat.one_shot_each"));
    CHECK(exclude_each_other("opt.galaxy.half_more_stars", "opt.galaxy.double_stars"));
    CHECK_FALSE(validate_rule_options(reg, RuleMode::remake, {all, defender}));
    std::size_t dropped = 0;
    CHECK(sanitize_rule_options(reg, RuleMode::remake, {all, defender}, &dropped) == std::vector<std::string>{all});
    CHECK(dropped == 1);
    std::vector<std::string> on{"fix.combat.battle_signs", "opt.view.cloaked_ships_stay_hidden"};
    const std::vector<std::string> before = on;
    CHECK(rule_choice_way(*choice, on) == 0);
    set_rule_choice(on, *choice, 1);
    CHECK(rule_choice_way(*choice, on) == 1);
    set_rule_choice(on, *choice, 2);
    CHECK(rule_choice_way(*choice, on) == 2);
    CHECK(std::ranges::is_sorted(on));
    CHECK(on.size() == 3);
    set_rule_choice(on, *choice, 0);
    CHECK(on == before);
}

TEST_CASE("rule options: the picks of an own race are one line with seven numbers, Remake only (#1887)", "[options]") {
    const auto reg = rule_option_registry();
    const RuleChoice* const choice = rule_choice_of("opt.newgame.race_picks_30");
    REQUIRE(choice != nullptr);
    REQUIRE(choice->ways.size() == 7);
    std::vector<std::string> on;
    std::vector<std::string_view> numbers;
    for (std::size_t click = 0; click < 7; ++click) {
        const std::size_t way = rule_choice_way(*choice, on);
        numbers.push_back(choice->ways[way].name_en);
        CHECK(validate_rule_options(reg, RuleMode::remake, on));
        CHECK(static_cast<bool>(validate_rule_options(reg, RuleMode::classic, on)) == on.empty());  // not in Classic
        set_rule_choice(on, *choice, (way + 1) % choice->ways.size());
    }
    CHECK(numbers == std::vector<std::string_view>{"10", "15", "20", "25", "30", "0", "5"});
    CHECK(on.empty());
    for (std::size_t k = 1; k < choice->ways.size(); ++k) {
        const RuleOptionDef* const def = find_rule_option(reg, choice->ways[k].id);
        REQUIRE(def != nullptr);
        CHECK_FALSE(def->recommended);
        CHECK_FALSE(available_in(*def, RuleMode::classic));
        CHECK(chosen_race_picks(std::vector<std::string>{std::string{def->id}}) ==
              std::stoi(std::string{choice->ways[k].name_en}));
    }
    CHECK(std::ranges::count_if(
              reg, [&](const RuleOptionDef& d) { return rule_choice_of(d.id) == choice && has_rule_line(d); }) == 1);
}

// The question boxes show the buttons of the original's picture, which read YES and NO with every language of the data
// (CONFIRM.LBX is the same file in all of them, #2907): no German help calls them JA or NEIN.
TEST_CASE("rule options: the German help names the buttons of a question as they read", "[sim][rules][options]") {
    const auto has_word = [](std::string_view text, std::string_view word) {
        for (std::size_t at = text.find(word); at != std::string_view::npos; at = text.find(word, at + 1)) {
            const auto letter = [&](std::size_t i) { return i < text.size() && text[i] >= 'A' && text[i] <= 'Z'; };
            if ((at == 0 || !letter(at - 1)) && !letter(at + word.size())) {
                return true;
            }
        }
        return false;
    };
    for (const RuleOptionDef& option : rule_option_registry()) {
        INFO(option.id << ": " << option.help_de);
        CHECK_FALSE(has_word(option.help_de, "JA"));
        CHECK_FALSE(has_word(option.help_de, "NEIN"));
    }
}
