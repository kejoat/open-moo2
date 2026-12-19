# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# ui: the screens and their framework (docs/design/ui-screens.md): input events, the 640x480 surface with the screen
# palette and the original's clip rules, the screen stack, the picture cache, and the screens themselves (so far the
# read-only galaxy map, #61). No SDL: the app translates platform events. One layer above render (it draws into
# render's canvas), beside platform.
openmoo2_add_module(ui
    SOURCES
        src/arrival_report_screen.cpp
        src/assets.cpp
        src/backdrop.cpp
        src/colonies_list_screen.cpp
        src/colony_marks.cpp
        src/list_map_box.cpp
        src/planet_note.cpp
        src/pop_icons.cpp
        src/titled_box.cpp
        src/build_queue_editor.cpp
        src/planets_list_screen.cpp
        src/help_areas.cpp
        src/help_window.cpp
        src/message_box.cpp
        src/map_boxes.cpp
        src/build_screen.cpp
        src/design_info.cpp
        src/refit_popup.cpp
        src/turn_note.cpp
        src/turn_summary_screen.cpp
        src/wrapped_text.cpp
        src/leader_offer_screen.cpp
        src/leaders_input.cpp
        src/leaders_screen.cpp
        src/audience_screen.cpp
        src/races_screen.cpp
        src/report_screen.cpp
        src/council_screen.cpp
        src/score_screen.cpp
        src/screen_chain.cpp
        src/fleets_screen.cpp
        src/fleet_panel.cpp
        src/tactical_panel.cpp
        src/tactical_screen.cpp
        src/colony_layout.cpp
        src/comfort_keys.cpp
        src/comfort_layer.cpp
        src/key_help_screen.cpp
        src/more_overlays.cpp
        src/colony_panel.cpp src/colony_send_box.cpp
        src/colony_screen.cpp
        src/galaxy_map.cpp
        src/game_menu.cpp
        src/game_menu_screen.cpp
        src/ground_model.cpp
        src/ground_screen.cpp
        src/map_camera.cpp
        src/map_layout.cpp
        src/map_zoom.cpp
        src/map_zoom_screen.cpp
        src/info_pages.cpp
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
        src/map_values.cpp
        src/new_game_screens.cpp
        src/news_screen.cpp
        src/pointer.cpp
        src/research_advisor.cpp
        src/research_screen.cpp
        src/rules_screen.cpp
        src/screen_stack.cpp
        src/settings_screen.cpp
        src/ship_design_screen.cpp
        src/ship_design_edit.cpp
        src/design_boxes.cpp
        src/star_system_popup.cpp
        src/battle_dialogs.cpp
        src/surface.cpp
        src/tooltips.cpp
        src/video.cpp
    DEPS openmoo2::core openmoo2::formats openmoo2::sim openmoo2::content openmoo2::render openmoo2::audio)
