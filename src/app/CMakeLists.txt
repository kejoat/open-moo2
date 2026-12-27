# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# app: the game program. The library (openmoo2::app) holds the command line, the main loop (screen stack, input
# translation, presentation) and the session (save + data); the executable openmoo2 is its main(). Screens live in ui.
openmoo2_add_module(app
    SOURCES
        src/app.cpp
        src/texts_notice.cpp
        src/main_entry.cpp
        src/start_box.cpp
        src/crash_info.cpp
        src/settings_notice.cpp
        src/file_notices.cpp
        src/hall_store.cpp
        src/kept_games.cpp
        src/running_rules.cpp
        src/auto_turn.cpp
        src/battle_log.cpp
        src/battle_questions.cpp
        src/colonist_orders.cpp
        src/translated_sentences.cpp
        src/colony_actions.cpp
        src/fleet_handlers.cpp
        src/colony_boxes.cpp
        src/build_lists.cpp
        src/comforts.cpp
        src/edge_scroll.cpp
        src/find_notes.cpp
        src/encyclopedia.cpp
        src/comforts_fleets.cpp
        src/data_names.cpp
        src/display_rows.cpp
        src/picture_row.cpp
        src/display_store.cpp
        src/game_inputs.cpp
        src/game_menu.cpp
        src/game_sound.cpp
        src/first_start.cpp
        src/home_star.cpp
        src/last_save.cpp
        src/import_flow.cpp
        src/import_screen.cpp
        src/import_texts.cpp
        src/hotseat.cpp
        src/hotseat_setup.cpp
        src/human_talk.cpp
        src/input_script.cpp
        src/map_boxes.cpp
        src/original_map_keys.cpp
        src/turn_box.cpp
        src/campaign_game.cpp
        src/campaign_guide.cpp
        src/campaign_boxes.cpp
        src/campaign_editor.cpp
        src/campaign_start.cpp
        src/menus.cpp
        src/mod_choice.cpp
        src/new_game.cpp
        src/planet_facts.cpp
        src/open_windows.cpp
        src/options.cpp
        src/own_pictures.cpp
        src/planets_undo.cpp
        src/send_here.cpp
        src/scouts.cpp
        src/start_screens.cpp
        src/screen_music.cpp
        src/scene_stage.cpp
        src/panel_extras.cpp
        src/forecast.cpp
        src/reimport.cpp
        src/replay_player.cpp
        src/moved_settings.cpp
        src/replay_record.cpp
        src/replay_screen.cpp
        src/save_slots.cpp
        src/job_memory.cpp
        src/rules_of_game.cpp
        src/saved_rules.cpp
        src/settings_effects.cpp
        src/settings_host.cpp
        src/settings_keeper.cpp
        src/settings_store.cpp
        src/sound_watch.cpp
        src/leader_offers.cpp
        src/ship_design_flow.cpp
        src/shown_names.cpp
        src/design_fill.cpp
        src/event_films.cpp
        src/film_stage.cpp
        src/run_turns.cpp
        src/turn_events.cpp
        src/turn_reports.cpp
        src/turn_record.cpp
        src/turn_run.cpp
        src/race_picks_window.cpp
        src/monster_demand_window.cpp
        src/turn_windows.cpp
        src/tutorial_offer.cpp
        src/undo.cpp
        src/wide_stage.cpp
    DEPS openmoo2::core openmoo2::formats openmoo2::sim openmoo2::content openmoo2::save openmoo2::campaign openmoo2::mods openmoo2::render
         openmoo2::ui openmoo2::platform openmoo2::audio)

add_executable(openmoo2 main.cpp own_console.cpp)
openmoo2_windows_program(openmoo2 "OpenMOO2")
target_link_libraries(openmoo2 PRIVATE openmoo2::app)
openmoo2_configure_target(openmoo2)
