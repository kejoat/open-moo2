// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The comfort settings values and their text file (#161).
#include "openmoo2/core/comfort_settings.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <format>
#include <string>
#include <utility>

#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/setting_places.hpp"

using namespace openmoo2;

TEST_CASE("comfort settings: defaults are the original's behaviour", "[core][settings]") {
    const ComfortSettings d = default_comfort_settings();
    CHECK(d.music_volume == kVolumeAuto);  // 50 in Classic, 100 in the Remake (#1677)
    CHECK(d.effects_volume == kVolumeAuto);
    CHECK(d.voice_volume == 100);
    CHECK(d.fade_speed == 100);
    CHECK(d.animation_speed == 100);
    CHECK_FALSE(d.skip_intro);
    CHECK_FALSE(d.auto_save_every_turn);
    CHECK(d.video_letterbox);  // films fill the window (#520)
    CHECK_FALSE(d.game.ship_initiative);
}

TEST_CASE("comfort settings: a byte order mark does not hide the first line", "[core][settings]") {
    const ComfortParse p = parse_comfort_settings(
        "\xEF\xBB\xBF"
        "widescreen = fill\nmusic_volume = 30\n");
    CHECK(p.warnings.empty());
    CHECK(p.settings.widescreen == Widescreen::fill);
    CHECK(p.settings.music_volume == 30);
}

TEST_CASE("game options: the battle switches that count in a turn go with its number", "[core][settings]") {
    CHECK(pack_game_options(GameOptions{}) >> kGameOptionCount == 0);  // as in numbers written before they were kept
    for (const bool fast : {false, true}) {
        for (const bool warning : {false, true}) {
            GameOptions from;
            from.battle.fast = fast;
            from.battle.missile_warning = warning;
            GameOptions into;
            into.battle.grid = true;  // screen only: stays the reader's
            unpack_game_options(pack_game_options(from), into);
            CHECK(into.battle == BattleSwitches{.fast = fast, .missile_warning = warning, .grid = true});
        }
    }
}

TEST_CASE("battle pace: a third word of battle_fast, normal in Classic (#2427)", "[core][settings][classic]") {
    const auto read = [](const std::string& word) { return parse_comfort_settings("battle_fast = " + word + "\n"); };
    // The two words of older files mean what they always did.
    CHECK(read("true").settings.game.battle == BattleSwitches{.fast = true});
    CHECK(read("false").settings.game.battle == BattleSwitches{});
    const ComfortParse half = read("half");
    CHECK(half.warnings.empty());
    CHECK(half.settings.game.battle == BattleSwitches{.half_fast = true});
    CHECK(parse_comfort_settings(format_comfort_settings(half.settings)).settings == half.settings);
    CHECK(read("quarter").warnings.size() == 1);
    CHECK(read("quarter").settings.game.battle == BattleSwitches{});
    CHECK(effective_comfort_settings(half.settings, false).game.battle.half_fast);
    CHECK(effective_comfort_settings(half.settings, true).game.battle == BattleSwitches{});
    CHECK(effective_comfort_settings(read("true").settings, true).game.battle.fast);
    // Neither a save nor a recorded turn knows of it.
    CHECK(pack_game_options(half.settings.game) == pack_game_options(GameOptions{}));
}

TEST_CASE("battle pace: after a loaded battle one of its two places counts (#2427)", "[core][settings]") {
    const BattleSwitches off{}, half{.half_fast = true}, fast{.fast = true};
    // An ordinary turn: what the battle left.
    for (const BattleSwitches& before : {off, half, fast}) {
        for (const BattleSwitches& after : {off, half, fast}) {
            CHECK(switches_after(before, before, after) == after);
        }
    }
    // The player has "half", the save was made after a click to "fast": the record begins without it.
    CHECK(switches_after(half, half, {.fast = true, .half_fast = true}) == fast);
    // The player has "fast" now, the save began with "off", and a click in the battle led to "half".
    CHECK(switches_after(fast, off, half) == half);
    // Nothing was clicked: the player's own stays, whatever the save began with.
    CHECK(switches_after(fast, off, off) == fast);
    CHECK(switches_after(half, {.fast = true, .half_fast = true}, {.fast = true, .half_fast = true}) == half);
    // The others go as before.
    CHECK(switches_after({.grid = true}, off, {.moves = true}) == BattleSwitches{.moves = true, .grid = true});
}

TEST_CASE("comfort settings: the formatted file parses back to the same values", "[core][settings]") {
    ComfortSettings s;
    s.music_volume = 30;
    s.effects_volume = 0;
    s.master_volume = 70;
    s.clicks_volume = 15;
    s.films_volume = 0;
    s.voice_volume = 80;
    s.fade_speed = 0;
    s.animation_speed = 150;
    s.skip_intro = true;
    s.auto_save_every_turn = true;
    s.video_letterbox = true;
    s.game.ship_initiative = true;
    s.game.battle = {.fast = true, .moves = true, .missile_warning = false, .shields = true, .grid = true};
    const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
    CHECK(p.warnings.empty());
    CHECK(p.settings == s);
}

TEST_CASE("comfort settings: the save folder and the original's switches round-trip and stay in Classic (#236)",
          "[core][settings]") {
    ComfortSettings s = default_comfort_settings();
    s.save_dir = "D:\\Games\\my {saves}";
    s.game.auto_save = false;
    s.game.enemy_moves = true;
    s.game.last_slot = 7;
    s.game.new_game = {.difficulty = 4,
                       .galaxy_size = 3,
                       .galaxy_age = 2,
                       .players = 13,
                       .random_players = true,
                       .tech_level = 0,
                       .tactical_combat = true,
                       .random_events = false,
                       .antarans = false};
    const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
    CHECK(p.warnings.empty());
    CHECK(p.settings == s);
    const ComfortSettings classic = effective_comfort_settings(s, true);
    CHECK(classic.save_dir == s.save_dir);
    CHECK(classic.game == s.game);
    CHECK(parse_comfort_settings("game_last_slot = 100\n").warnings.size() == 1);
    CHECK(
        parse_comfort_settings("game_declined_states = 0123456789abcdef:133795812000000000 a:-12\n").warnings.empty());
    CHECK(parse_comfort_settings("game_declined_states = somebody's name\n").warnings.size() == 1);
    // A number that no page can show keeps the default (#952).
    const ComfortParse wrong = parse_comfort_settings("new_game_players = 14\nnew_game_difficulty = 5\n");
    CHECK(wrong.warnings.size() == 2);
    CHECK(wrong.settings.game.new_game == LastNewGame{});
}

TEST_CASE("comfort settings: bad lines warn and keep the default of that key", "[core][settings]") {
    const ComfortParse p = parse_comfort_settings(
        "# comment\r\nmusic_volume = 140\r\nEFFECTS_VOLUME=40\r\nfade_speed = 10\r\nskip_intro = maybe\r\n"
        "nonsense\r\nunknown_key = 1\r\nanimation_speed = 200\r\n");
    CHECK(p.settings.music_volume == 100);
    CHECK(p.settings.effects_volume == 40);
    CHECK(p.settings.fade_speed == 100);
    CHECK_FALSE(p.settings.skip_intro);
    CHECK(p.settings.animation_speed == 200);
    REQUIRE(p.warnings.size() == 5);
    CHECK(p.warnings[0].find("line 2") != std::string::npos);
    CHECK(p.warnings[0].find("music_volume") != std::string::npos);
    CHECK(p.warnings[0].find("140") != std::string::npos);
}

TEST_CASE("comfort settings: Classic keeps the original's looks and rules, the user's volumes and skip",
          "[core][settings]") {
    ComfortSettings s;
    s.music_volume = 20;
    s.fade_speed = 0;
    s.animation_speed = 200;
    s.skip_intro = true;
    s.auto_save_every_turn = true;
    s.video_letterbox = true;
    s.game.ship_initiative = true;
    const ComfortSettings c = effective_comfort_settings(s, true);
    CHECK(c.music_volume == 20);
    CHECK(c.skip_intro);
    CHECK(c.game.ship_initiative);  // the original has this setting itself
    CHECK(c.fade_speed == 100);
    CHECK(c.animation_speed == 100);
    CHECK_FALSE(c.auto_save_every_turn);
    CHECK_FALSE(c.video_letterbox);
    s.music_volume = volume_in_use(s.music_volume, false);
    s.effects_volume = volume_in_use(s.effects_volume, false);
    s.clicks_volume = s.films_volume = s.effects_volume;
    CHECK(effective_comfort_settings(s, false) == s);
}

TEST_CASE("comfort settings: the depth of the map is on at first and never in Classic (#1005)", "[core][settings]") {
    CHECK(default_comfort_settings().comforts.map_depth);
    CHECK_FALSE(effective_comfort_settings(default_comfort_settings(), true).comforts.map_depth);
    // The words of its trial, among them the one that is gone.
    for (const auto& [word, on] : {std::pair{"strong", true}, std::pair{"light", true}, std::pair{"off", false}}) {
        const ComfortParse p = parse_comfort_settings(std::string{"map_depth = "} + word + "\n");
        CHECK(p.warnings.empty());
        CHECK(p.settings.comforts.map_depth == on);
    }
}

TEST_CASE("comfort settings: overlays are off by default, round-trip and are forced off in Classic (#170)",
          "[core][settings]") {
    CHECK_FALSE(default_comfort_settings().overlays.any());
    ComfortSettings s;
    s.overlays = {
        .scan_range = true, .colony_badges = true, .fleet_ships = false, .arrivals = true, .list_growth = true};
    const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
    CHECK(p.warnings.empty());
    CHECK(p.settings.overlays == s.overlays);
    CHECK(effective_comfort_settings(s, false).overlays == s.overlays);
    CHECK_FALSE(effective_comfort_settings(s, true).overlays.any());
    const ComfortParse bad = parse_comfort_settings("overlay_arrivals = perhaps\noverlay_scan_range = on\n");
    CHECK(bad.warnings.size() == 1);
    CHECK(bad.settings.overlays.scan_range);
    CHECK_FALSE(bad.settings.overlays.arrivals);
}

TEST_CASE("comfort settings: the choice for colour sight sets its two switches (#463)", "[core][settings][access]") {
    const auto read = [](std::string_view text) {
        const ComfortParse p = parse_comfort_settings(text);
        CHECK(p.warnings.empty());
        return p.settings.access;
    };
    CHECK(read("") == AccessSettings{});
    // A kind wins over the lines of the switches, in any order.
    const AccessSettings red_green = read(
        "access_colour_sight = red_green\naccess_signs = false\naccess_line_colours = false\naccess_calm = true\n");
    CHECK((red_green.signs && red_green.line_colours && red_green.calm));
    const AccessSettings blue_yellow = read("access_line_colours = true\naccess_colour_sight = Blue_Yellow\n");
    CHECK((blue_yellow.signs && !blue_yellow.line_colours));
    CHECK(read("access_colour_sight = none\n").signs);
    // Files from before the choice: the switches count.
    const AccessSettings old = read("access_signs = true\n");
    CHECK((old.signs && !old.line_colours && old.sight == ColourSight::own));
    CHECK(read("access_signs = true\naccess_line_colours = true\n").sight == ColourSight::red_green);
    CHECK(read("access_colour_sight = own\n") == AccessSettings{});  // nothing on: no help
    CHECK(parse_comfort_settings("access_colour_sight = purple\n").warnings.size() == 1);
    // Every choice comes back as it was written.
    for (const ColourSightChoice& c : kColourSights) {
        CHECK(&colour_sight_choice(c.sight) == &c);
        ComfortSettings s;
        s.access.line_colours = c.sight == ColourSight::own;
        choose_colour_sight(s.access, c.sight);
        CHECK(parse_comfort_settings(format_comfort_settings(s)).settings == s);
    }
}

TEST_CASE("comfort settings: a changed switch turns the colour sight into the player's own choice (#463)",
          "[core][settings][access]") {
    AccessSettings s;
    choose_colour_sight(s, ColourSight::none);
    s.calm = true;
    fit_colour_sight(s);
    CHECK(s.sight == ColourSight::none);  // the other switches have nothing to do with it
    s.signs = false;
    s.line_colours = true;
    fit_colour_sight(s);
    CHECK(s.sight == ColourSight::own);
    s.signs = true;
    fit_colour_sight(s);
    CHECK(s.sight == ColourSight::red_green);
    s.signs = s.line_colours = false;
    fit_colour_sight(s);
    CHECK(s.sight == ColourSight::normal);
}

TEST_CASE("comfort settings: the language and the remembered rule choice round-trip", "[core][settings]") {
    ComfortSettings s;
    CHECK(s.language == Language::english);
    CHECK_FALSE(s.last_rules_classic);
    CHECK_FALSE(s.last_rules_remake);
    // Unset values write no rule lines at all.
    CHECK(format_comfort_settings(s).find("\nlast_rules") == std::string::npos);
    // Nobody chose a language: the file says so, and the program takes the data's (#235).
    CHECK(format_comfort_settings(s).find("\n#language = auto\n") != std::string::npos);
    CHECK_FALSE(parse_comfort_settings(format_comfort_settings(s)).settings.language_chosen);
    s.language = Language::german;
    s.language_chosen = true;
    s.last_rules_classic = std::vector<std::string>{"fix.a.b", "fix.c.d"};
    s.last_rules_remake = std::vector<std::string>{};  // chosen "None": an empty list is a choice too
    const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
    CHECK(p.warnings.empty());
    CHECK(p.settings == s);
    REQUIRE(p.settings.last_rules_remake);
    CHECK(p.settings.last_rules_remake->empty());
}

TEST_CASE("comfort settings: rule ids are trimmed, lower-cased, sorted and listed once; a bad language warns",
          "[core][settings]") {
    const ComfortParse p =
        parse_comfort_settings("last_rules_remake =  Fix.B.b , fix.a.a,, fix.B.b\nlanguage = klingon\n");
    REQUIRE(p.settings.last_rules_remake);
    CHECK(*p.settings.last_rules_remake == std::vector<std::string>{"fix.a.a", "fix.b.b"});
    CHECK(p.settings.language == Language::english);
    REQUIRE(p.warnings.size() == 1);
    CHECK(p.warnings[0].find("language") != std::string::npos);
    CHECK(p.warnings[0].find("klingon") != std::string::npos);
    CHECK_FALSE(p.settings.language_chosen);
    CHECK(parse_comfort_settings("language = en\n").settings.language_chosen);
    CHECK(parse_comfort_settings("language = de\n").settings.language == Language::german);
    CHECK(parse_comfort_settings("language = auto\n").warnings.empty());
}

TEST_CASE("comfort settings: Classic keeps the language and the remembered choice", "[core][settings]") {
    ComfortSettings s;
    s.language = Language::german;
    s.language_chosen = true;
    s.last_rules_classic = std::vector<std::string>{"fix.a.b"};
    s.last_rules_remake = std::vector<std::string>{"opt.x.y"};
    const ComfortSettings c = effective_comfort_settings(s, true);
    CHECK(c.language == Language::german);
    CHECK(c.language_chosen);
    CHECK(c.last_rules_classic == s.last_rules_classic);
    CHECK(c.last_rules_remake == s.last_rules_remake);
}

TEST_CASE("comfort settings: the comforts round-trip, stay in their range and are off in Classic (#234)",
          "[core][settings][comforts]") {
    const ComfortSettings d = default_comfort_settings();
    CHECK(d.comforts.screen_keys);
    CHECK(d.comforts.turn_warning);  // both on at the start (#433)
    CHECK(d.comforts.tooltips);
    CHECK_FALSE(effective_comfort_settings(d, true).comforts.turn_warning);  // Classic never has them
    CHECK_FALSE(effective_comfort_settings(d, true).comforts.tooltips);
    const ComfortParse saved = parse_comfort_settings("turn_warning = false\ntooltips = false\n");
    CHECK_FALSE(saved.settings.comforts.turn_warning);  // the player's saved choice stays
    CHECK_FALSE(saved.settings.comforts.tooltips);
    CHECK(d.comforts.autosave_slots == 1);
    ComfortSettings s;
    for (const ComfortFlag& f : kComfortFlags) {
        s.comforts.*(f.member) = !(s.comforts.*(f.member));
    }
    for (const OverlayFlag& f : kMoreOverlayFlags) {
        s.overlays.*(f.member) = true;
    }
    s.overlays.areas = MapAreaStyle::soft;
    s.comforts.autosave_slots = 7;
    const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
    CHECK(p.warnings.empty());
    CHECK(p.settings == s);
    s.music_volume = volume_in_use(s.music_volume, false);
    s.effects_volume = volume_in_use(s.effects_volume, false);
    s.clicks_volume = s.films_volume = s.effects_volume;
    CHECK(effective_comfort_settings(s, false) == s);
    const ComfortSettings classic = effective_comfort_settings(s, true);
    CHECK(classic.comforts == ComfortFeatures::none());
    CHECK(classic.overlays == OverlaySettings{});
    const ComfortParse bad = parse_comfort_settings("autosave_slots = 11\nquick_save = perhaps\n");
    CHECK(bad.warnings.size() == 2);
    CHECK(bad.settings == silent_file_config().comfort);
}

TEST_CASE("comfort settings: the technology tree goes round only when the player says so, never in Classic (#2412)",
          "[core][settings][comforts]") {
    CHECK_FALSE(default_comfort_settings().comforts.tree_round);
    const ComfortParse on = parse_comfort_settings("tech_tree_round = true\n");
    CHECK(on.warnings.empty());
    CHECK(effective_comfort_settings(on.settings, false).comforts.tree_round);
    CHECK_FALSE(effective_comfort_settings(on.settings, true).comforts.tree_round);
}

TEST_CASE(
    "comfort settings: the pictures of the encyclopedia stand still only when the player says so, never in Classic "
    "(#2471)",
    "[core][settings][comforts]") {
    CHECK_FALSE(default_comfort_settings().comforts.book_still);
    const ComfortParse on = parse_comfort_settings("encyclopedia_still = true\n");
    CHECK(on.warnings.empty());
    CHECK(effective_comfort_settings(on.settings, false).comforts.book_still);
    CHECK_FALSE(effective_comfort_settings(on.settings, true).comforts.book_still);
    // The trial of what stop shows is over (#2499): a file that has its line is right, and the next one is without it.
    for (const char* const word : {"true", "false"}) {
        const ComfortParse old = parse_comfort_settings(std::string{"encyclopedia_stop_still = "} + word + "\n");
        CHECK(old.warnings.empty());
        CHECK(format_comfort_settings(old.settings).find("encyclopedia_stop_still") == std::string::npos);
    }
}

TEST_CASE("comfort settings: the tutorial marks with light only when the player says so, never in Classic (#2501)",
          "[core][settings][comforts]") {
    CHECK_FALSE(default_comfort_settings().comforts.tutorial_light);
    const ComfortParse on = parse_comfort_settings("tutorial_light = true\n");
    CHECK(on.warnings.empty());
    CHECK(effective_comfort_settings(on.settings, false).comforts.tutorial_light);
    CHECK_FALSE(effective_comfort_settings(on.settings, true).comforts.tutorial_light);
}

TEST_CASE("comfort settings: the encyclopedia hides future technology at first and nothing in Classic (#2418)",
          "[core][settings][comforts]") {
    CHECK(default_comfort_settings().comforts.book_hide == BookHide::future);
    for (const BookHideChoice& choice : kBookHides) {
        INFO("choice " << choice.word);
        ComfortSettings s;
        s.comforts.book_hide = choice.hide;
        const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
        CHECK(p.warnings.empty());
        CHECK(p.settings.comforts.book_hide == choice.hide);
        CHECK(effective_comfort_settings(p.settings, false).comforts.book_hide == choice.hide);
        CHECK(effective_comfort_settings(p.settings, true).comforts.book_hide == BookHide::nothing);
    }
    CHECK(parse_comfort_settings("encyclopedia_hides = everything\n").warnings.size() == 1);
}

TEST_CASE("comfort settings: every style of the areas is kept, an unknown one is off with a warning (#698)",
          "[core][settings][overlay]") {
    for (const MapAreaStyleChoice& choice : kMapAreaStyles) {
        INFO("style " << choice.word);
        ComfortSettings s;
        s.overlays.areas = choice.style;
        const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
        CHECK(p.warnings.empty());
        CHECK(p.settings.overlays.areas == choice.style);
    }
    // A style of our own trials that never came into the game.
    const ComfortParse old = parse_comfort_settings("overlay_areas = sectors\n");
    CHECK(old.settings.overlays.areas == MapAreaStyle::off);
    REQUIRE(old.warnings.size() == 1);
    CHECK(old.warnings.front().find("sectors") != std::string::npos);
}

TEST_CASE(
    "comfort settings: tax rate, settlers, chance and German names are on at first and never in Classic (#701 to "
    "#703, #1051)",
    "[core][settings][comforts]") {
    for (const auto member : {&ComfortFeatures::tax_rate, &ComfortFeatures::settlers, &ComfortFeatures::research_chance,
                              &ComfortFeatures::natural_names, &ComfortFeatures::map_buttons}) {
        CHECK(default_comfort_settings().comforts.*member);
        CHECK(effective_comfort_settings(default_comfort_settings(), false).comforts.*member);
        CHECK_FALSE(effective_comfort_settings(default_comfort_settings(), true).comforts.*member);
    }
    const ComfortParse saved = parse_comfort_settings(
        "map_tax_rate = false\nsummary_settlers = false\nresearch_chance = false\nnatural_names = false\n"
        "map_buttons = false\n");
    CHECK(saved.warnings.empty());
    CHECK_FALSE(saved.settings.comforts.tax_rate);
    CHECK_FALSE(saved.settings.comforts.settlers);
    CHECK_FALSE(saved.settings.comforts.research_chance);
    CHECK_FALSE(saved.settings.comforts.natural_names);
    CHECK_FALSE(saved.settings.comforts.map_buttons);  // DESIGN and CODEX on the map (#1892)
}

// The owner's choice S132 (#1053): a new player switches them on himself, on the page Gameplay.
TEST_CASE("comfort settings: running turns and all ships waiting are off at first and never in Classic (S132)",
          "[core][settings][comforts]") {
    for (const auto& [member, key] : {std::pair{&ComfortFeatures::run_turns, "run_turns"},
                                      std::pair{&ComfortFeatures::battle_wait_all, "battle_wait_all"}}) {
        INFO(key);
        CHECK_FALSE(default_comfort_settings().comforts.*member);
        const std::size_t place = setting_place(key);
        REQUIRE(place != kNoSettingPlace);
        CHECK(kSettingPlaces[place].section == "gameplay");
        // A file keeps what it says; for older files without a choice see settings_file_test.cpp (Q103).
        const ComfortParse on = parse_comfort_settings(std::string{key} + " = true\n");
        CHECK(on.warnings.empty());
        CHECK(on.settings.comforts.*member);
        CHECK(effective_comfort_settings(on.settings, false).comforts.*member);
        CHECK_FALSE(effective_comfort_settings(on.settings, true).comforts.*member);
        CHECK(parse_comfort_settings(format_comfort_settings(on.settings)).settings.comforts.*member);
    }
}

TEST_CASE("comfort settings: widescreen round-trips and is off in Classic (#164)", "[core][settings]") {
    CHECK(default_comfort_settings().widescreen == Widescreen::fill);  // a new player (#1055)
    for (int n = 0; n < kWidescreenCount; ++n) {
        const auto w = static_cast<Widescreen>(n);
        ComfortSettings s;
        s.widescreen = w;
        const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
        CHECK(p.warnings.empty());
        CHECK(p.settings.widescreen == w);
        CHECK(effective_comfort_settings(s, false).widescreen == w);
        CHECK(effective_comfort_settings(s, true).widescreen == Widescreen::off);
    }
    // The shapes by their words (#2934); the three words of before mean what they did.
    for (const auto& [word, w] : {std::pair{"off", Widescreen::off},
                                  {"crisp", Widescreen::crisp},
                                  {"fill", Widescreen::fill},
                                  {"16:9", Widescreen::shape_16_9},
                                  {"21:9", Widescreen::shape_21_9},
                                  {"32:9", Widescreen::shape_32_9}}) {
        CAPTURE(word);
        CHECK(parse_comfort_settings(std::string{"widescreen = "} + word).settings.widescreen == w);
        CHECK(keeps_shape(w) == (w != Widescreen::crisp && w != Widescreen::fill));
        CHECK(fills_window(w) == (w != Widescreen::crisp && w != Widescreen::off));
    }
    const ComfortParse bad = parse_comfort_settings("widescreen = yes\n");
    CHECK(bad.warnings.size() == 1);
    CHECK(bad.settings.widescreen == Widescreen::crisp);
}

TEST_CASE("comfort settings: a file that does not name widescreen keeps the preset of before (#1055)",
          "[core][settings]") {
    CHECK(parse_comfort_settings("").settings.widescreen == Widescreen::crisp);
    CHECK(parse_comfort_settings("music_volume = 30\n").settings.widescreen == Widescreen::crisp);
    CHECK(parse_comfort_settings("widescreen = fill\n").settings.widescreen == Widescreen::fill);
    CHECK(silent_file_config().comfort.widescreen == Widescreen::crisp);
    CHECK(default_comfort_settings().widescreen == Widescreen::fill);
    CHECK(silent_file_config().program == ProgramSettings{});
}

TEST_CASE("comfort settings: Classic begins at half the volume like the original, the Remake at the whole one (#1677)",
          "[core][settings]") {
    const auto in_use = [](const ComfortSettings& stored, bool classic) {
        const ComfortSettings s = effective_comfort_settings(stored, classic);
        return std::pair{s.music_volume, s.effects_volume};
    };
    // Nobody has set a volume: a new player.
    CHECK(in_use({}, true) == std::pair{50, 50});
    CHECK(in_use({}, false) == std::pair{100, 100});
    const std::string fresh = format_comfort_settings({});
    CHECK(fresh.find("\n#music_volume = auto\n") != std::string::npos);
    CHECK(parse_comfort_settings(fresh).settings == default_comfort_settings());
    // What the player has set counts in both modes, also the whole volume and silence.
    for (const int volume : {0, 40, 50, 100}) {
        CAPTURE(volume);
        ComfortSettings s;
        s.music_volume = volume;
        const std::string text = format_comfort_settings(s);
        CHECK(text.find(std::format("\nmusic_volume = {}\n", volume)) != std::string::npos);
        const ComfortSettings back = parse_comfort_settings(text).settings;
        CHECK(in_use(back, true) == std::pair{volume, 50});
        CHECK(in_use(back, false) == std::pair{volume, 100});
    }
    // A file from before, with or without these lines: nothing changes for that player.
    const std::string before =
        "## Music.\n## Values: a whole number 0 to 100. Default: 100. Example: music_volume = 40\n"
        "#music_volume = 100\n\n";
    for (const std::string& text : {std::string{}, std::string{"widescreen = fill\n"}}) {
        CHECK(in_use(parse_comfort_settings(text).settings, true) == std::pair{100, 100});
    }
    CHECK(in_use(parse_comfort_settings(before).settings, true).first == 100);
    CHECK(parse_comfort_settings("music_volume = 101\n").warnings.size() == 1);
}

TEST_CASE("comfort settings: the picture size is automatic, round-trips and is not in Classic (#454)",
          "[core][settings]") {
    CHECK(default_comfort_settings().picture_size == 0);
    CHECK(format_comfort_settings({}).find("\n#picture_size = auto\n") != std::string::npos);
    for (const int size : {0, 1, 3, kPictureSizeMax}) {
        CAPTURE(size);
        ComfortSettings s;
        s.picture_size = size;
        const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
        CHECK(p.warnings.empty());
        CHECK(p.settings.picture_size == size);
        CHECK(effective_comfort_settings(s, false).picture_size == size);
        CHECK(effective_comfort_settings(s, true).picture_size == 0);
    }
    for (const std::string_view bad : {"0", "-1", "17", "2x", "large", ""}) {
        CAPTURE(bad);
        const ComfortParse p = parse_comfort_settings("picture_size = " + std::string{bad} + "\n");
        CHECK(p.warnings.size() == 1);
        CHECK(p.settings.picture_size == 0);
    }
    CHECK(parse_comfort_settings("picture_size = AUTO\n").warnings.empty());
}

TEST_CASE("comfort settings: the old monitor look is off, round-trips and stays in Classic (#307)",
          "[core][settings][monitor]") {
    ComfortSettings s = default_comfort_settings();
    CHECK(s.monitor.preset == MonitorPreset::off);
    CHECK_FALSE(s.monitor.values().enabled());
    for (const MonitorPreset preset : {MonitorPreset::off, MonitorPreset::light, MonitorPreset::strong}) {
        s.monitor.preset = preset;
        const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
        CHECK(p.warnings.empty());
        CHECK(p.settings.monitor == s.monitor);
    }
    s.monitor.set(&MonitorValues::curve, 70);  // one value: the player's own look, starting from the strong one
    CHECK(s.monitor.preset == MonitorPreset::own);
    CHECK(s.monitor.values() == MonitorValues{60, 50, 50, 40, 70, 0});
    CHECK(parse_comfort_settings(format_comfort_settings(s)).settings.monitor == s.monitor);
    CHECK(effective_comfort_settings(s, true).monitor == s.monitor);
    // The colour tone (#3008): in no preset, and alone it asks for no shader.
    CHECK(kMonitorLight.tone == 0);
    CHECK(kMonitorStrong.tone == 0);
    s.monitor = {};
    s.monitor.set(&MonitorValues::tone, 50);
    CHECK(s.monitor.values() == MonitorValues{0, 0, 0, 0, 0, 50});
    CHECK_FALSE(s.monitor.values().enabled());
    CHECK(parse_comfort_settings(format_comfort_settings(s)).settings.monitor == s.monitor);
    const ComfortParse bad = parse_comfort_settings("monitor_look = crt\nmonitor_glow = 101\n");
    CHECK(bad.warnings.size() == 2);
    CHECK(bad.settings.monitor == MonitorSettings{});
}

TEST_CASE("comfort settings: tips are on at first, a told one is remembered, Classic has none (#1053)",
          "[core][settings][comforts][classic]") {
    const ComfortSettings fresh = default_comfort_settings();
    CHECK(fresh.comforts.tips);
    CHECK_FALSE(fresh.tip_wait_all_told);
    CHECK_FALSE(effective_comfort_settings(fresh, true).comforts.tips);
    const ComfortParse p = parse_comfort_settings("show_tips = false\ntip_wait_all_told = true\n");
    CHECK(p.warnings.empty());
    CHECK_FALSE(p.settings.comforts.tips);
    CHECK(p.settings.tip_wait_all_told);
    const ComfortParse again = parse_comfort_settings(format_comfort_settings(p.settings));
    CHECK_FALSE(again.settings.comforts.tips);
    CHECK(again.settings.tip_wait_all_told);
}

TEST_CASE("comfort settings: clicks and films are as loud as the effects until the player sets them (#1873)",
          "[core][settings]") {
    // A file from before: its two volumes sound as they did.
    const ComfortSettings before = parse_comfort_settings("music_volume = 30\neffects_volume = 40\n").settings;
    const ComfortSettings remake = effective_comfort_settings(before, false);
    CHECK(remake.master_volume == 100);
    CHECK(remake.music_volume == 30);
    CHECK(remake.effects_volume == 40);
    CHECK(remake.clicks_volume == 40);
    CHECK(remake.films_volume == 40);
    // Each by itself.
    const ComfortSettings own =
        parse_comfort_settings("master_volume = 60\neffects_volume = 40\nclicks_volume = 0\nfilms_volume = 90\n")
            .settings;
    const ComfortSettings now = effective_comfort_settings(own, false);
    CHECK(now.master_volume == 60);
    CHECK(now.effects_volume == 40);
    CHECK(now.clicks_volume == 0);
    CHECK(now.films_volume == 90);
    // Classic knows the original's two only.
    const ComfortSettings classic = effective_comfort_settings(own, true);
    CHECK(classic.master_volume == 100);
    CHECK(classic.effects_volume == 40);
    CHECK(classic.clicks_volume == 40);
    CHECK(classic.films_volume == 40);
}

TEST_CASE("comfort settings: Classic has the original's music whatever the Remake plays (#1882)",
          "[core][settings][classic]") {
    CHECK(default_comfort_settings().music_choice == MusicChoice::original);
    const ComfortSettings all = parse_comfort_settings("music_choice = all\n").settings;
    CHECK(effective_comfort_settings(all, false).music_choice == MusicChoice::all);
    CHECK(effective_comfort_settings(all, true).music_choice == MusicChoice::original);
}

// Always = also with calm pictures and epilepsy friendly, whose switches hold everything else (#2936).
TEST_CASE("moving pointers: as the other animations, always or never (#2936)", "[core][settings]") {
    for (const bool animations : {false, true}) {
        for (const bool calm : {false, true}) {
            CHECK(pointers_move(PointerMotion::as_others, animations, calm) == (animations && !calm));
            CHECK(pointers_move(PointerMotion::always, animations, calm));
            CHECK_FALSE(pointers_move(PointerMotion::never, animations, calm));
        }
    }
    // A file from before: what was on did not count while the pictures were calm, and off stays off.
    for (const auto& [word, motion] : {std::pair{"true", PointerMotion::as_others},
                                       {"TRUE", PointerMotion::as_others},
                                       {"false", PointerMotion::never},
                                       {"yes", PointerMotion::as_others},
                                       {"on", PointerMotion::as_others},
                                       {"1", PointerMotion::as_others},
                                       {"no", PointerMotion::never},
                                       {"Off", PointerMotion::never},
                                       {"0", PointerMotion::never},
                                       {"auto", PointerMotion::as_others},
                                       {"always", PointerMotion::always},
                                       {"never", PointerMotion::never}}) {
        CAPTURE(word);
        const ComfortParse p = parse_comfort_settings(std::string{"pointer_moves = "} + word);
        CHECK(p.settings.pointer_moves == motion);
        CHECK(p.warnings.empty());
    }
    CHECK_FALSE(parse_comfort_settings("pointer_moves = sometimes").warnings.empty());
}

TEST_CASE("pointer size: kept in the file, 100 in Classic (#2425)", "[core][settings][classic]") {
    CHECK(default_comfort_settings().pointer_size == 100);
    ComfortSettings s;
    s.pointer_size = 200;
    CHECK(parse_comfort_settings(format_comfort_settings(s)).settings.pointer_size == 200);
    CHECK(effective_comfort_settings(s, false).pointer_size == 200);
    CHECK(effective_comfort_settings(s, true).pointer_size == 100);
    // The movements of the races' pointers (#2440): on at first, never in Classic.
    CHECK(default_comfort_settings().pointer_moves == PointerMotion::as_others);
    for (const PointerMotion motion : {PointerMotion::as_others, PointerMotion::always, PointerMotion::never}) {
        s.pointer_moves = motion;
        CHECK(parse_comfort_settings(format_comfort_settings(s)).settings.pointer_moves == motion);
        CHECK(effective_comfort_settings(s, false).pointer_moves == motion);
        CHECK(effective_comfort_settings(s, true).pointer_moves == PointerMotion::never);
    }
    // The largest size was 400 until #2615: such a file counts as 200, and nothing in it is a mistake.
    for (const char* large : {"200", "201", "300", "400", "9999"}) {
        const ComfortParse p = parse_comfort_settings(std::string{"pointer_scale = "} + large);
        CHECK(p.settings.pointer_size == 200);
        CHECK(p.warnings.empty());
        CHECK(effective_comfort_settings(p.settings, true).pointer_size == 100);
    }
    CHECK(parse_comfort_settings("pointer_scale = 50\n").settings.pointer_size == 50);
    for (const char* wrong : {"49", "-300", "large"}) {
        const ComfortParse p = parse_comfort_settings(std::string{"pointer_scale = "} + wrong);
        CHECK(p.settings.pointer_size == 100);
        CHECK(p.warnings.size() == 1);
    }
}

// 100 percent is what 150 was: who had chosen 150 or more keeps the look, as far as the list has it (#2981).
TEST_CASE("pointer size: a size chosen before the larger pointers is taken over once (#2981)",
          "[core][settings][classic]") {
    for (const auto& [before, now] :
         {std::pair{50, 50}, {75, 75}, {100, 100}, {125, 100}, {150, 100}, {200, 125}, {400, 125}}) {
        CAPTURE(before);
        const std::string old = "pointer_size = " + std::to_string(before) + "\n";
        const ComfortParse p = parse_comfort_settings(old);
        CHECK(p.settings.pointer_size == now);
        CHECK(p.warnings.empty());
        CHECK(effective_comfort_settings(p.settings, true).pointer_size == 100);
        // The same on every later start, also when the file is written anew each time.
        std::string file = old;
        for (int start = 0; start < 3; ++start) {
            const RefreshedConfig next = refresh_config(file);
            REQUIRE(next.state != RefreshedConfig::State::refused);
            file = next.state == RefreshedConfig::State::done ? next.text : file;
            CHECK(parse_comfort_settings(file).settings.pointer_size == now);
        }
        // What the player chooses from then on counts, the default too: the old line is over.
        for (const int chosen : {200, 100, 150, 50, 100}) {
            CAPTURE(chosen);
            PlayerConfig config = parse_config(file).config;
            config.comfort.pointer_size = chosen;
            file = update_config(file, config);
            CHECK(parse_comfort_settings(file).settings.pointer_size == chosen);
        }
    }
    // A file of the version before, as that version wrote it, with the line in its place.
    std::string file = format_config({});
    const std::size_t at = file.find("\n#pointer_scale = 100");
    REQUIRE(at != std::string::npos);
    file.replace(at, std::string_view{"\n#pointer_scale = 100"}.size(), "\npointer_size = 150");
    CHECK(parse_comfort_settings(file).settings.pointer_size == 100);
    // Today's line goes before the old one, wherever it stands.
    CHECK(parse_comfort_settings("pointer_scale = 150\npointer_size = 200\n").settings.pointer_size == 150);
    CHECK(parse_comfort_settings("pointer_size = 200\npointer_scale = 150\n").settings.pointer_size == 150);
}
