# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# ui: the screens and their framework (docs/design/ui-screens.md): input events, the 640x480 surface with the screen
# palette and the original's clip rules, the screen stack, the picture cache, and the screens themselves (so far the
# read-only galaxy map, #61). No SDL: the app translates platform events. One layer above render (it draws into
# render's canvas), beside platform.
openmoo2_add_module(ui
    SOURCES
        src/access.cpp src/guide_places.cpp src/battle_access.cpp src/soft_effects.cpp src/empire_look.cpp
        src/box_scale.cpp
        src/box_zoom.cpp
    src/key_map.cpp
    src/key_page_screen.cpp
    src/key_sounds.cpp
        src/arrival_report_screen.cpp
        src/assets.cpp
        src/backdrop.cpp
        src/colonies_list_screen.cpp
        src/colony_sorts.cpp
        src/colony_marks.cpp
        src/lettering.cpp
        src/broad_letters.cpp
        src/menu_letters.cpp
        src/menu_pictures.cpp
        src/options_screen.cpp
        src/list_map_box.cpp
        src/plain_arrow.cpp
        src/planet_note.cpp
        src/pop_icons.cpp
        src/titled_box.cpp
        src/choice_box.cpp
        src/room_screen.cpp
        src/research_help.cpp
        src/scroll_bar.cpp
        src/frame_bar.cpp
        src/colony_bar.cpp
        src/build_queue_editor.cpp
        src/planets_list_screen.cpp
        src/help_areas.cpp
        src/help_window.cpp
        src/message_box.cpp
        src/more_empires_art.cpp
        src/find_screen.cpp
        src/encyclopedia_book.cpp
        src/encyclopedia_screen.cpp
        src/tech_tree_screen.cpp
        src/turning_picture.cpp
        src/word_division.cpp
        src/book_pictures.cpp
        src/book_room.cpp
        src/picture_fit.cpp
        src/note_screens.cpp
        src/text_edit.cpp
        src/text_edit_draw.cpp
        src/text_input.cpp
        src/field_mark.cpp
        src/map_boxes.cpp
        src/build_screen.cpp
        src/design_info.cpp
        src/refit_popup.cpp
        src/turn_note.cpp
        src/turn_summary_screen.cpp
        src/wrapped_text.cpp
        src/leader_offer_screen.cpp
        src/leader_notice_screen.cpp
        src/leaders_input.cpp
        src/late_words.cpp
        src/leader_titles.cpp
        src/leaders_screen.cpp
        src/leader_gifts.cpp
        src/leaders_wide.cpp
        src/leader_skill_help.cpp
        src/leader_words.cpp
        src/minefield_help.cpp
        src/map_glide.cpp
        src/map_visit.cpp
        src/map_growth.cpp
        src/map_names.cpp
        src/audience_outline.cpp
        src/audience_request.cpp
        src/audience_screen.cpp
        src/races_screen.cpp
        src/report_screen.cpp
        src/council_screen.cpp
        src/own_hall.cpp
        src/own_scene.cpp
        src/score_screen.cpp
        src/screen_chain.cpp
        src/fleets_actions.cpp
        src/frame_sides.cpp
        src/fleets_panel.cpp
        src/fleets_screen.cpp
        src/fleet_panel.cpp src/ship_window.cpp src/battle_portrait.cpp src/battle_windows.cpp src/battle_tiles.cpp
        src/battle_tiles_view.cpp src/battle_letters.cpp src/battle_panel_screen.cpp
        src/battle_panel_preview.cpp
        src/tactical_panel.cpp
        src/tactical_options.cpp
        src/tactical_anim.cpp
        src/tactical_aura.cpp src/tactical_devices.cpp src/tactical_device_use.cpp
        src/tactical_beam_draw.cpp
        src/tactical_beams.cpp
        src/tactical_bolts.cpp
        src/tactical_effects.cpp
        src/tactical_formations.cpp
        src/tactical_hits.cpp
        src/tactical_boarding.cpp
        src/tactical_screen.cpp src/tactical_light.cpp src/battle_light.cpp
        src/colony_layout.cpp
        src/comfort_keys.cpp
        src/comfort_layer.cpp
        src/turn_line.cpp
        src/tutorial_layer.cpp
        src/tutorial_marks.cpp
        src/key_help_screen.cpp
        src/button_words.cpp
        src/race_words.cpp
        src/quiet_line.cpp
        src/fleet_figures.cpp
        src/fleet_marks.cpp
        src/build_lists_screen.cpp
        src/more_overlays.cpp
        src/map_area_fields.cpp
        src/map_area_shapes.cpp
        src/map_areas.cpp
        src/colony_panel.cpp src/colony_send_box.cpp
        src/colony_screen.cpp
        src/galaxy_map.cpp
        src/empire_room.cpp
        src/galaxy_settings_screen.cpp
        src/game_menu.cpp
        src/game_menu_screen.cpp
        src/load_screen.cpp
        src/save_screen.cpp
        src/delete_box.cpp
        src/menu_colours.cpp
        src/ground_model.cpp
        src/ground_screen.cpp
        src/garrison_box.cpp
        src/map_camera.cpp
        src/map_bar.cpp
        src/map_layout.cpp
        src/map_zoom.cpp
        src/map_distance_screen.cpp
        src/map_zoom_screen.cpp
        src/info_pages.cpp
        src/info_own_pages.cpp
        src/info_codex.cpp
        src/info_lists.cpp
        src/info_reference.cpp
        src/growing_box.cpp
        src/info_screen.cpp
        src/info_summary.cpp
        src/event_clip_screen.cpp
        src/invader_room_screen.cpp
        src/science_screen.cpp
        src/landing_screen.cpp
        src/native_look.cpp
        src/net_join_screen.cpp
        src/net_room_screen.cpp
        src/map_figures.cpp
        src/map_star_names.cpp
        src/map_values.cpp
        src/hotseat_screens.cpp
        src/human_answer_screen.cpp
        src/new_game_screens.cpp
        src/news_screen.cpp
        src/picks_again_screen.cpp
        src/monster_demand_screen.cpp
        src/pointer.cpp
        src/pointer_set.cpp
        src/research_advisor.cpp
        src/research_list.cpp
        src/research_screen.cpp
        src/replay_bar.cpp
        src/rules_screen.cpp
        src/rules_change_screen.cpp
        src/screen_stack.cpp
        src/campaign_list_screen.cpp src/campaign_pages.cpp src/campaign_stations_screen.cpp
        src/mods_screen.cpp
        src/mod_page_screen.cpp
        src/own_files_screen.cpp
        src/mod_panels.cpp
        src/mod_orders_screen.cpp
        src/game_scripts_screen.cpp
        src/editor_draw.cpp
        src/editor_keys.cpp
        src/editor_screen.cpp
        src/console_frame.cpp
        src/editor_console.cpp
        src/editor_console_draw.cpp
        src/editor_parts.cpp
        src/editor_chart.cpp
        src/editor_check.cpp
        src/editor_check_draw.cpp
        src/editor_texts.cpp
        src/editor_texts_draw.cpp
        src/editor_chart_draw.cpp
        src/editor_chart_places.cpp
        src/editor_rules.cpp
        src/editor_rules_draw.cpp
        src/editor_rules_places.cpp
        src/chart_art.cpp
        src/chart_ways.cpp
        src/reading_font.cpp
        src/star_map.cpp
        src/message_log_screen.cpp
        src/run_status_screen.cpp
        src/page_buttons.cpp
        src/settings_pages.cpp
        src/settings_rows.cpp
        src/settings_screen.cpp
        src/ship_design_screen.cpp
        src/ship_design_edit.cpp
        src/design_boxes.cpp
        src/design_frame.cpp
        src/design_picture.cpp
        src/design_sort.cpp
        src/star_system_popup.cpp
        src/battle_dialogs.cpp
        src/bombing_report_screen.cpp
        src/surface.cpp
        src/tooltips.cpp
        src/video.cpp
        src/wide_build.cpp
        src/wide_colony.cpp
        src/wide_columns.cpp
        src/wide_design.cpp
        src/tall_picture.cpp
        src/wide_fleets.cpp
        src/wide_info.cpp
        src/wide_landscape.cpp
        src/wide_leaders.cpp
        src/wide_lists.cpp
        src/wide_paintings.cpp
        src/menu_space.cpp
        src/wide_races.cpp
        src/wide_scenes.cpp
        src/wide_tactical.cpp
    DEPS openmoo2::core openmoo2::formats openmoo2::sim openmoo2::content openmoo2::editor openmoo2::render openmoo2::audio)

# The letters for long texts (#1726, docs/design/reading-font.md): a tool of ours makes pictures of the font Inter, which
# comes unchanged through cmake/vcpkg-ports. The tool refuses every other file than the one with this SHA-256.
set(inter_sha256 4989b125924991b90d05b2d16e0e388c48f7d5bb8b30539bbf9c755278d0ccaf)
find_file(OPENMOO2_INTER_FONT "openmoo2-inter/InterVariable.ttf" REQUIRED)
add_executable(openmoo2_make_reading_letters tools/make_reading_letters.cpp)
openmoo2_configure_target(openmoo2_make_reading_letters)
target_link_libraries(openmoo2_make_reading_letters PRIVATE openmoo2::core)
set(reading_letters "${CMAKE_CURRENT_BINARY_DIR}/made/reading_letters.inc")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/made")
add_custom_command(OUTPUT "${reading_letters}"
    COMMAND openmoo2_make_reading_letters "${OPENMOO2_INTER_FONT}" ${inter_sha256} "${reading_letters}"
    DEPENDS openmoo2_make_reading_letters "${OPENMOO2_INTER_FONT}"
    COMMENT "Pictures of the letters for long texts"
    VERBATIM)
target_sources(openmoo2_ui PRIVATE "${reading_letters}")
target_include_directories(openmoo2_ui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/made")
