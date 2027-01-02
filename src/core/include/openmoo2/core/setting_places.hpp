// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where every setting stands (#601, #540): its section of openmoo2.ini, the small heading in it, and the order. The
// first six sections are the pages of the options (docs/design/menus.md), the last three are on no page. This is the
// one list for the file (config_file.cpp) and for the pages (ui/settings_pages.hpp). A new setting = one line here at
// its place; without it the build (switches from the shared tables) or the test "every key has its place" fails. Its
// row on the page has the same key; the test "every setting stands on exactly one page" finds one without a row.
#include <array>
#include <cstddef>
#include <string_view>

#include "openmoo2/core/key_bindings.hpp"

namespace openmoo2 {

struct SettingPlace {
    std::string_view section{};
    std::string_view heading{};  // empty: the section has none
    std::string_view key{};
    std::string_view no_row{};  // why the page has no row for it; empty = it has one
};

// A key that begins with this is no line of the file, but a row of the page that opens a window.
inline constexpr std::string_view kWindowRow = "open:";
[[nodiscard]] constexpr bool is_window_row(std::string_view key) noexcept {
    return key.starts_with(kWindowRow);
}

inline constexpr std::string_view kOwnKeysPlace = "key_*";  // stands for the key_<action> of every kKeyActions

inline constexpr auto kSettingPlaces = std::to_array<SettingPlace>({
    {"graphics", "Window", "start_as"},
    {"graphics", "Window", "fullscreen", "older form of start_as, only read"},
    {"graphics", "Window", "monitor"},
    {"graphics", "Window", "resolution"},
    {"graphics", "Window", "window_size", "in a window the row 'resolution' sets it"},
    {"graphics", "Window", "widescreen"},
    {"graphics", "Window", "picture_size"},
    {"graphics", "Window", "vsync"},

    {"graphics", "Movement", "fade_speed"},
    {"graphics", "Movement", "animation_speed"},
    {"graphics", "Movement", "game_animations"},
    {"graphics", "Movement", "game_expanding_help"},

    {"graphics", "Films", "video_letterbox"},
    {"graphics", "Films", "skip_intro"},

    {"graphics", "Old monitor", "monitor_look"},
    {"graphics", "Old monitor", "monitor_scanlines"},
    {"graphics", "Old monitor", "monitor_stripes"},
    {"graphics", "Old monitor", "monitor_glow"},
    {"graphics", "Old monitor", "monitor_corners"},
    {"graphics", "Old monitor", "monitor_curve"},
    {"graphics", "Old monitor", "monitor_tone"},

    {"graphics", "Pictures", "own_pictures"},
    {"graphics", "Pictures", "open:own_pictures_list"},
    {"graphics", "Pictures", "different_text"},

    {"sound", "Volume", "master_volume"},
    {"sound", "Volume", "music_volume"},
    {"sound", "Volume", "effects_volume"},
    {"sound", "Volume", "clicks_volume"},
    {"sound", "Volume", "films_volume"},
    {"sound", "Volume", "background_mute"},
    {"sound", "Volume", "voice_volume", "without effect: the game has no voices outside its films"},

    {"sound", "Music", "music_choice"},
    {"sound", "Music", "open:next_track"},
    {"sound", "Music", "music_crossfade"},
    {"sound", "Music", "music_ducking"},

    {"sound", "Output", "sound_device"},
    {"sound", "Output", "speakers"},
    {"sound", "Output", "music_rear"},
    {"sound", "Output", "sound_places"},
    {"sound", "Output", "room_sound"},
    {"sound", "Output", "clean_sound"},
    {"sound", "Output", "own_sounds"},
    {"sound", "Output", "open:own_sounds_list"},

    {"gameplay", "Rules", "last_rules_remake"},
    {"gameplay", "Rules", "last_rules_classic", "Classic only, which has no pages"},
    {"gameplay", "Rules", "open:fixes"},
    {"gameplay", "Rules", "open:changes"},
    {"gameplay", "Rules", "open:galaxy"},
    {"gameplay", "Rules", "custom_rules", "picked in the rules window"},
    {"gameplay", "Rules", "own_rules_1", "stored and picked in the rules window"},
    {"gameplay", "Rules", "own_rules_2", "the same window"},
    {"gameplay", "Rules", "own_rules_3", "the same window"},

    {"gameplay", "Battles", "ship_initiative", "a rule of each game in the Remake (#940): in the row 'open:changes'"},
    {"gameplay", "Battles", "battle_fast"},
    {"gameplay", "Battles", "battle_missile_warning"},
    {"gameplay", "Battles", "battle_forecast"},
    {"gameplay", "Battles", "battle_hide_cloaked"},
    {"gameplay", "Battles", "battle_wait_all"},

    {"gameplay", "Saving", "game_auto_save"},
    {"gameplay", "Saving", "auto_save_every_turn"},
    {"gameplay", "Saving", "autosave_slots"},
    {"gameplay", "Saving", "quick_save"},
    {"gameplay", "Saving", "save_in_battle"},

    {"gameplay", "End of the turn", "turn_warning"},
    {"gameplay", "End of the turn", "game_turn_wait"},
    {"gameplay", "End of the turn", "run_turns"},
    {"gameplay", "End of the turn", "run_limit"},
    {"gameplay", "End of the turn", "game_enemy_moves", "without effect, in the original too"},

    {"gameplay", "A run of turns stops at", "stop_arrivals"},
    {"gameplay", "A run of turns stops at", "stop_fleets"},
    {"gameplay", "A run of turns stops at", "stop_battles"},
    {"gameplay", "A run of turns stops at", "stop_diplomacy"},
    {"gameplay", "A run of turns stops at", "stop_leaders"},
    {"gameplay", "A run of turns stops at", "stop_spies"},
    {"gameplay", "A run of turns stops at", "stop_events"},
    {"gameplay", "A run of turns stops at", "stop_summary"},

    {"gameplay", "Helpers", "tutorial", "the first tour of older versions, only read"},
    {"gameplay", "Helpers", "build_lists"},
    {"gameplay", "Helpers", "build_list", "the player's lists, changed in their own window"},
    {"gameplay", "Helpers", "scouts"},
    {"gameplay", "Helpers", "undo_orders"},
    {"gameplay", "Helpers", "encyclopedia_hides"},
    {"gameplay", "Helpers", "game_drop_endless_items"},
    {"gameplay", "Helpers", "show_tips"},
    {"gameplay", "Helpers", "open:tips"},
    {"gameplay", "Helpers", "tutorial_light"},

    {"gameplay", "Recording", "replays"},
    {"gameplay", "Recording", "open:replay"},

    {"controls", "Keys", "open:keys"},
    {"controls", "Keys", "keys_screens"},
    {"controls", "Keys", "keys_idle"},
    {"controls", "Keys", "keys_fleets"},
    {"controls", "Keys", "design_fill"},

    {"controls", "Mouse", "pointer"},
    {"controls", "Mouse", "pointer_scale"},
    {"controls", "Mouse", "pointer_size", "of an older version, only read"},
    {"controls", "Mouse", "pointer_moves"},
    {"controls", "Mouse", "wheel_lists"},
    {"controls", "Mouse", "wheel_settings"},
    {"controls", "Mouse", "edge_scroll"},
    {"controls", "Mouse", "seamless_zoom"},
    {"controls", "Mouse", "map_depth"},
    {"controls", "Mouse", "game_auto_select_ships"},
    {"controls", "Mouse", "game_auto_select_colony"},

    {"controls", "Own keys", "key_*", "the row 'open:keys' opens their page"},

    {"interface", "Language", "language"},
    {"interface", "Language", "data_language"},
    {"interface", "Language", "natural_names"},
    {"interface", "Language", "open:import"},

    {"interface", "Help and search", "tooltips"},
    {"interface", "Help and search", "encyclopedia"},
    {"interface", "Help and search", "encyclopedia_still"},
    {"interface", "Help and search", "tech_tree_round"},
    {"interface", "Help and search", "find_by_name"},
    {"interface", "Help and search", "map_notes"},

    {"interface", "Galaxy map", "overlay_scan_range"},
    {"interface", "Galaxy map", "overlay_ship_range"},
    {"interface", "Galaxy map", "overlay_areas"},
    {"interface", "Galaxy map", "overlay_unexplored"},
    {"interface", "Galaxy map", "overlay_colony_badges"},
    {"interface", "Galaxy map", "overlay_colony_state"},
    {"interface", "Galaxy map", "overlay_production"},
    {"interface", "Galaxy map", "overlay_fleet_ships"},
    {"interface", "Galaxy map", "overlay_arrivals"},
    {"interface", "Galaxy map", "overlay_order_turns"},
    {"interface", "Galaxy map", "game_relocation_lines"},
    {"interface", "Galaxy map", "map_tax_rate"},
    {"interface", "Galaxy map", "map_buttons"},
    {"interface", "Galaxy map", "campaign_goals"},

    {"interface", "Lists and boxes", "overlay_list_growth"},
    {"interface", "Lists and boxes", "overlay_list_net"},
    {"interface", "Lists and boxes", "overlay_distances"},
    {"interface", "Lists and boxes", "overlay_fleet_figures"},
    {"interface", "Lists and boxes", "overlay_research_turns"},
    {"interface", "Lists and boxes", "research_chance"},

    {"interface", "Messages", "message_log"},
    {"interface", "Messages", "log_keep"},
    {"interface", "Messages", "game_turn_summary"},
    {"interface", "Messages", "game_serious_reports"},
    {"interface", "Messages", "summary_settlers"},
    {"interface", "Messages", "game_event_news"},

    {"interface", "Leaders", "leaders_gifts"},
    {"interface", "Leaders", "leaders_map_names"},
    {"interface", "Leaders", "leaders_card"},

    {"interface", "Battle", "battle_moves"},
    {"interface", "Battle", "battle_shields"},
    {"interface", "Battle", "battle_grid"},
    {"interface", "Battle", "battle_follow"},
    {"interface", "Battle", "battle_tiles"},
    {"interface", "Battle", "battle_numbers"},
    {"interface", "Battle", "open:battle_panel"},
    {"interface", "Battle", "battle_panel_own", "the row 'open:battle_panel' opens its page"},
    {"interface", "Battle", "battle_panel_target", "the same page"},
    {"interface", "Battle", "battle_specials", "of an older version, only read"},
    {"interface", "Battle", "battle_crew", "of an older version, only read"},
    {"interface", "Battle", "battle_ships_to_move", "of an older version, only read"},
    {"interface", "Battle", "battle_target_systems", "of an older version, only read"},
    {"interface", "Battle", "battle_target_weapons", "of an older version, only read"},
    {"interface", "Battle", "battle_target_crew", "of an older version, only read"},
    {"interface", "Battle", "battle_window_order", "of an older version, only read"},

    {"accessibility", "Colours", "access_colour_sight"},
    {"accessibility", "Colours", "access_signs"},
    {"accessibility", "Colours", "access_line_colours"},

    {"accessibility", "Reading and rest", "access_large_boxes"},
    {"accessibility", "Reading and rest", "access_messages_stay"},
    {"accessibility", "Reading and rest", "access_calm"},
    {"accessibility", "Reading and rest", "access_no_fades"},
    {"accessibility", "Reading and rest", "access_epilepsy"},

    {"program", "", "mode"},
    {"program", "", "data_dir"},
    {"program", "", "save_dir"},

    {"log", "", "log_detailed"},
    {"log", "", "log_level"},
    {"log", "", "log_modules"},
    {"log", "", "log_size"},
    {"log", "", "log_files"},
    {"log", "", "log_small_size"},
    {"log", "", "log_small_files"},

    {"remembered", "", "game_last_slot"},
    {"remembered", "", "game_declined_states"},
    {"remembered", "", "game_load_folder"},
    {"remembered", "", "campaign_scripts_allowed"},
    {"remembered", "", "mod_panels_on"},
    {"remembered", "", "mod_orders_on"},
    {"remembered", "", "new_game_difficulty"},
    {"remembered", "", "new_game_galaxy_size"},
    {"remembered", "", "new_game_galaxy_age"},
    {"remembered", "", "new_game_players"},
    {"remembered", "", "new_game_random_players"},
    {"remembered", "", "new_game_tech_level"},
    {"remembered", "", "new_game_tactical_combat"},
    {"remembered", "", "new_game_random_events"},
    {"remembered", "", "new_game_invaders"},
    {"remembered", "", "moved_settings"},
    {"remembered", "", "tip_wait_all_told"},
    {"remembered", "", "mods"},
    {"remembered", "", "rules_against_mods"},
    {"remembered", "", "data_language_told"},
    {"remembered", "", "tutorial_offered"},
    {"remembered", "", "network_hint_read"},
    {"remembered", "", "tutorial_step", "the first tour of older versions, only read"},
});

inline constexpr std::size_t kNoSettingPlace = static_cast<std::size_t>(-1);

// The index in kSettingPlaces of a key, kNoSettingPlace when it has none.
[[nodiscard]] constexpr std::size_t setting_place(std::string_view key) noexcept {
    constexpr std::string_view kPrefix = "key_";
    if (key.starts_with(kPrefix)) {
        for (const KeyAction& action : kKeyActions) {
            if (action.id == key.substr(kPrefix.size())) {
                key = kOwnKeysPlace;
                break;
            }
        }
    }
    for (std::size_t i = 0; i < kSettingPlaces.size(); ++i) {
        if (kSettingPlaces[i].key == key) {
            return i;
        }
    }
    return kNoSettingPlace;
}

// Whether every entry of a table with a member `key` has a place; for static_assert.
template <class Table>
[[nodiscard]] constexpr bool all_have_a_place(const Table& table) noexcept {
    for (const auto& entry : table) {
        if (setting_place(entry.key) == kNoSettingPlace) {
            return false;
        }
    }
    return true;
}

}  // namespace openmoo2
