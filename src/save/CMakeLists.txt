# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# save: Reading and writing the original save format (1.31 SAVEn.GAM, #50) and the conversion to the simulation records
# (#61), the sidecar next to a save (#118), the Remake save format (#157).
openmoo2_add_module(save SOURCES src/save.cpp src/fields.cpp src/field_tables.cpp src/game_state.cpp src/colony_state.cpp
                    src/colony_panel.cpp
                    src/economy_state.cpp src/sidecar.cpp src/research_state.cpp src/turn_state.cpp
                    src/save_with_sidecar.cpp src/colonies_list.cpp src/build_screen.cpp src/planets_list.cpp src/trip_planner.cpp
                    src/leaders_screen.cpp src/races_screen.cpp src/ship_design_screen.cpp
                    src/fleets.cpp src/before_orders.cpp src/names.cpp src/fleet_panel.cpp src/map_values.cpp src/message_queue.cpp src/new_game_state.cpp src/player_marks.cpp src/seats.cpp src/remake_save.cpp src/wide_save.cpp src/links.cpp src/player_copy.cpp src/person_numbers.cpp
                    DEPS openmoo2::core openmoo2::sim)
