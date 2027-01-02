# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# sim: Deterministic simulation (ADR 0005): records, commands, turn processing, RNG. No I/O, no clock, no SDL.
# So far: the RNG (header only), the galaxy records and the player view of the read-only galaxy map (#61).
openmoo2_add_module(sim SOURCES src/player_view.cpp src/galaxy_rules.cpp src/galaxy_generator.cpp
 src/galaxy_settings.cpp src/empire_layout.cpp src/empire_fields.cpp
    src/economy_rules.cpp src/rule_numbers.cpp src/planet_prospects.cpp src/economy.cpp src/economy_growth.cpp src/economy_empire.cpp src/economy_turn.cpp
    src/economy_production.cpp src/commands.cpp src/commands_colonise.cpp src/turn_windows.cpp src/commands_diplomacy.cpp src/colonist_transport.cpp src/settlers.cpp src/commands_design.cpp src/colony_orders.cpp src/commands_empire.cpp src/commands_fleet.cpp src/command_summary.cpp src/colony_breakdown.cpp src/diplomacy_player.cpp src/diplomacy_galaxy.cpp src/report_tabs.cpp src/build_screen_view.cpp src/outlook.cpp src/build_plan.cpp src/explore.cpp src/battle_forecast.cpp src/combat_rules.cpp src/combat_core.cpp src/combat_damage.cpp src/combat_missile.cpp
    src/combat_auto.cpp src/combat_strategic.cpp src/battles.cpp src/colony_attack.cpp src/colony_loss.cpp src/colony_popup.cpp src/star_colonies.cpp src/star_links.cpp
    src/combat_special.cpp src/combat_damage_fixes.cpp src/tactical_damage_fixes.cpp src/ground.cpp src/combat_ground.cpp
    src/tactical_geometry.cpp src/tactical_ai.cpp src/tactical_play.cpp src/tactical_fighters.cpp src/tactical_fixes.cpp src/tactical_turn.cpp src/tactical_moves.cpp src/tactical_order.cpp src/tactical_forecast.cpp src/tactical_text.cpp
    src/tactical_setup.cpp src/tactical_end.cpp
    src/research_rules.cpp src/research.cpp src/diplomacy_rules.cpp src/diplomacy.cpp src/diplomacy_ai.cpp
    src/diplomacy_talk.cpp src/espionage_rules.cpp src/espionage.cpp src/leader_rules.cpp src/leaders.cpp src/leaders_ai.cpp src/leader_orders.cpp src/commands_leaders.cpp
    src/event_rules.cpp src/events.cpp src/council_rules.cpp src/council.cpp src/endgame.cpp src/hall_of_fame.cpp src/score_view.cpp src/info_view.cpp src/summary_messages.cpp src/council_view.cpp src/research_view.cpp src/tech_tree.cpp src/research_list.cpp
    src/new_game.cpp src/planets_list.cpp src/fleets_view.cpp src/fleet_details.cpp src/ship_window.cpp src/movement_rules.cpp src/movement.cpp src/movement_supply.cpp
    src/movement_trip.cpp src/movement_retreat.cpp src/turn.cpp src/mission.cpp src/map_counts.cpp src/empire_record.cpp src/campaign_orders.cpp src/script_orders.cpp src/turn_history.cpp src/turn_small.cpp src/turn_reports.cpp src/invaders.cpp src/battle_film.cpp src/ai_rules.cpp src/ai_buildings.cpp src/ai_data.cpp
    src/ai_needs.cpp src/ai_colonies.cpp src/ai_colonise.cpp src/ai_power.cpp src/ai_planet_defence.cpp src/ai_worth.cpp src/ai_planner.cpp src/ai_deficit.cpp src/ai_fleets.cpp src/ai_fleet_data.cpp src/ai_fleet_attack.cpp src/ai_fleet_colony.cpp src/ai_fleet_defence.cpp src/ai_fleet_misc.cpp src/design_rules.cpp src/ship_design.cpp src/ship_design_ai.cpp src/ship_design_screen.cpp src/design_editor.cpp src/design_order.cpp src/design_fill.cpp
    src/new_game_rules.cpp src/new_game_start.cpp src/advanced_start.cpp src/race_rules.cpp src/race_description.cpp src/last_race.cpp src/custom_race.cpp src/picks_again.cpp src/rule_options.cpp src/mod_switches.cpp src/rule_limits.cpp src/remembered_rules.cpp src/rule_fixes.cpp src/running_rules.cpp src/rule_lines.cpp
    src/log_words.cpp src/order_numbers.cpp
    DEPS openmoo2::core)
