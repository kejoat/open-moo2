// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Classic stays pure (rule 0), asked of every setting there is: a new switch that somebody forgets in
// ComfortFeatures::none() would be on in Classic, and a test that compares with none() itself does not notice (#1167).
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <set>
#include <string>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/config_file.hpp"

using namespace openmoo2;

namespace {

// What Classic takes from the player's file: the sound, the language, the place of the saves, what is only remembered,
// the look of an old monitor, and the original's own switches. A new name here is a decision, not a repair of a test.
const std::set<std::string>& kept_in_classic() {
    static const std::set<std::string> kNames{"music_volume",
                                              "effects_volume",
                                              "voice_volume",
                                              "skip_intro",
                                              "language",
                                              "data_language",  // of the data, not of the look
                                              "save_dir",
                                              "last_rules_classic",
                                              "last_rules_remake",
                                              "custom_rules",  // kept, not used: of the Remake's window
                                              "own_rules_1",
                                              "own_rules_2",
                                              "own_rules_3",
                                              "build_list",  // kept, not used: the switch is off
                                              "monitor_look",
                                              "monitor_scanlines",
                                              "monitor_stripes",
                                              "monitor_glow",
                                              "monitor_corners",
                                              "monitor_curve",
                                              "monitor_tone",
                                              "game_animations",
                                              "game_expanding_help",
                                              "game_auto_save",
                                              "game_turn_wait",
                                              "game_enemy_moves",
                                              "game_drop_endless_items",
                                              "game_auto_select_ships",
                                              "game_auto_select_colony",
                                              "game_relocation_lines",
                                              "game_turn_summary",
                                              "game_serious_reports",
                                              "game_event_news",
                                              "ship_initiative",
                                              "battle_fast",
                                              "battle_moves",
                                              "battle_missile_warning",
                                              "battle_shields",
                                              "battle_grid",
                                              "game_last_slot",
                                              "game_declined_states",  // remembered, Classic never asks
                                              "game_load_folder",

                                              "campaign_scripts_allowed",  // the same
                                              "mod_panels_on",             // of the Remake's mods: Classic has none
                                              "mod_orders_on"};            // the same
    return kNames;
}

ComfortSettings in_classic(const std::string& text) {
    return effective_comfort_settings(parse_config(text).config.comfort, true);
}

}  // namespace

TEST_CASE("Classic: every switch of ours is off, whatever its default says", "[core][settings][classic]") {
    // As a new player starts, and with every switch turned on.
    ComfortSettings all;
    for (const ComfortFlag& f : kComfortFlags) {
        all.comforts.*(f.member) = true;
    }
    for (const OverlayFlag& f : kMoreOverlayFlags) {
        all.overlays.*(f.member) = true;
    }
    for (const AccessFlag& f : kAccessFlags) {
        all.access.*(f.member) = true;
    }
    for (const ComfortSettings& stored : {default_comfort_settings(), all}) {
        const ComfortSettings classic = effective_comfort_settings(stored, true);
        for (const ComfortFlag& f : kComfortFlags) {
            INFO(f.key);
            CHECK_FALSE(classic.comforts.*(f.member));
        }
        for (const OverlayFlag& f : kMoreOverlayFlags) {
            INFO(f.key);
            CHECK_FALSE(classic.overlays.*(f.member));
        }
        for (const AccessFlag& f : kAccessFlags) {
            INFO(f.key);
            CHECK_FALSE(classic.access.*(f.member));
        }
        CHECK_FALSE(classic.overlays.any());
        CHECK_FALSE(classic.auto_save_every_turn);
        CHECK_FALSE(classic.video_letterbox);
        CHECK(classic.widescreen == Widescreen::off);
        CHECK(classic.fade_speed == 100);
        CHECK(classic.animation_speed == 100);
    }
}

TEST_CASE("Classic: a line of the file changes nothing unless it stands in the list above", "[core][config][classic]") {
    const ComfortSettings plain = in_classic("");
    std::set<std::string> names;
    for (const ConfigKeyInfo& k : config_keys()) {
        names.insert(k.key);
        if (kept_in_classic().contains(k.key) || k.key.starts_with("new_game_")) {  // the last new game, remembered
            continue;
        }
        INFO(k.key << " = " << k.example);
        CHECK(in_classic(std::format("{} = {}\n", k.key, k.example)) == plain);
    }
    for (const std::string& name : kept_in_classic()) {  // no name of the list is out of date
        INFO(name);
        CHECK(names.contains(name));
    }
}
