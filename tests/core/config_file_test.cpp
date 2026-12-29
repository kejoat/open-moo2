// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The text of openmoo2.ini (#318): the table of keys, reading, writing and updating.
#include "openmoo2/core/config_file.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <set>

using namespace openmoo2;

namespace {

// Whether a text holds a part, and how often.
bool has(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}

std::size_t count(std::string_view text, std::string_view part) {
    std::size_t n = 0;
    for (std::size_t at = 0; (at = text.find(part, at)) != std::string_view::npos; at += part.size()) {
        ++n;
    }
    return n;
}

// A configuration in which every kind of key has another value than the default.
PlayerConfig changed_config() {
    PlayerConfig c;
    c.program = {.mode = GameMode::classic,
                 .data_dir = "D:\\Games\\my {data} # = x",
                 .window_width = 800,
                 .window_height = 600,
                 .monitor = "My # monitor = 2",
                 .resolution_width = 1920,
                 .resolution_height = 1080,
                 .start_as = StartAs::fullscreen,
                 .vsync = false,
                 .pointer = PointerChoice::system,
                 .log = {.small_size_mb = 2,
                         .small_files = 1,
                         .detailed = true,
                         .level = "trace",
                         .modules = "sim=trace, ui=info",
                         .size_mb = 50,
                         .files = 9}};
    c.comfort.language = Language::german;
    c.comfort.language_chosen = true;
    c.comfort.music_volume = 3;
    c.comfort.last_rules_remake = std::vector<std::string>{};
    c.comfort.own_rules.custom = std::vector<std::string>{"-fix.c.d", "fix.a.b"};
    c.comfort.own_rules.places[1] = std::vector<std::string>{"none"};
    c.comfort.build_lists = {{.name = "One", .items = {1, 2}}, {.name = "Two", .items = {3}}};
    c.comfort.keys.keys[1] = {key_of('x'), KeyChord{}};
    return c;
}

}  // namespace

TEST_CASE("configuration file: a new file reads back without a warning", "[core][config]") {
    for (const PlayerConfig& c : {PlayerConfig{}, changed_config()}) {
        const ConfigParse p = parse_config(format_config(c));
        INFO((p.warnings.empty() ? std::string{} : p.warnings.front()));
        CHECK(p.warnings.empty());
        CHECK(p.config == c);
    }
}

TEST_CASE("configuration file: every key stands once with meaning, values, default and a valid example",
          "[core][config]") {
    const std::string text = format_config({});
    std::set<std::string> names;
    for (const ConfigKeyInfo& k : config_keys()) {
        INFO(k.key);
        CHECK(names.insert(k.key).second);
        CHECK_FALSE(k.meaning.empty());
        CHECK_FALSE(k.values.empty());
        CHECK(has(text, std::format("\n[{}]\n", k.section)));
        // Active, or switched off with '#' when nothing is chosen.
        CHECK(count(text, std::format("\n{} =", k.key)) + count(text, std::format("\n#{} =", k.key)) == 1);
        const ConfigParse example = parse_config(std::format("{} = {}\n", k.key, k.example));
        CHECK(example.warnings.empty());
        if (k.heading != "Own keys" && !k.key.starts_with("last_rules")) {
            CHECK_FALSE(example.config == PlayerConfig{});  // the example shows a change
        }
    }
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = text.find('\n', at);
        CHECK(end - at <= 112);  // readable without scrolling sideways
        at = end + 1;
    }
}

TEST_CASE("configuration file: bad lines are named with line, key and allowed values", "[core][config]") {
    const ConfigParse p = parse_config(
        "[graphics]\nwindow_size = big\nvsync = maybe\n[log]\nlog_level = loud\nlog_modules = info\nlog_files = 0\n"
        "mode = remake\n[nonsense]\nfoo = 1\n");
    REQUIRE(p.warnings.size() == 6);
    CHECK(p.warnings[0] == "line 2: window_size = 'big' is not valid (auto or WIDTHxHEIGHT); the default is kept");
    CHECK(has(p.warnings[1], "line 3: vsync = 'maybe'"));
    CHECK(has(p.warnings[4], "a whole number 1 to 20"));
    CHECK(has(p.warnings[5], "line 10: unknown setting 'foo'"));
    CHECK(p.config == silent_file_config());
}

TEST_CASE("configuration file: an update keeps everything of the player's", "[core][config]") {
    std::string text = format_config({});
    CHECK(update_config(text, {}) == text);

    // A file as a player leaves it: own comments and spelling, an unknown line, a wrong value.
    const std::string own =
        "# mine\r\n[sound]\r\n  Music_Volume=50\r\n; louder\r\neffects_volume = loud\r\n\r\n[mods]\r\nshiny = yes\r\n";
    PlayerConfig c = parse_config(own).config;
    c.comfort.music_volume = 60;
    const std::string out = update_config(own, c);
    CHECK(has(out, "\r\n\r\n# mine\r\n\r\n[graphics]\r\n"));
    CHECK(has(out, "Example: music_volume = 40\r\n  Music_Volume=60\r\n\r\n"));
    CHECK(
        has(out, "Example: effects_volume = 80\r\neffects_volume = 100\r\n; louder\r\neffects_volume = loud\r\n\r\n"));
    CHECK(out.ends_with("[mods]\r\nshiny = yes\r\n"));
    CHECK(count(out, "\n") == count(out, "\r\n"));
    CHECK(has(out, "\r\n#voice_volume = 100\r\n"));              // missing keys came in
    CHECK(out.find("voice_volume = 100") < out.find("[mods]"));  // in their section
    CHECK(count(out, "[sound]") == 1);
    CHECK(count(out, "[graphics]") == 1);
    CHECK(count(out, "## --- Volume ---") == 1);
    CHECK(parse_config(out).config == c);
    CHECK(update_config(out, c) == out);  // stable from then on
}

// #1015: each side of a battle's panel is one line.
TEST_CASE("configuration file: the tiles of a battle's panel", "[core][config]") {
    const ComfortParse some = parse_comfort_settings(
        "battle_panel_own = Weapons , ship, crew TAB,specials hidden\nbattle_panel_target = ship, systems\n");
    CHECK(some.warnings.empty());
    const BattlePanelTiles& tiles = some.settings.comforts.battle_panel;
    CHECK(tiles_text(tiles.own) == "weapons, ship, crew tab, specials hidden, systems hidden, initiative hidden");
    CHECK(tiles_text(tiles.target) == "ship, systems, crew hidden, weapons hidden");
    CHECK(parse_comfort_settings(format_comfort_settings(some.settings)).settings == some.settings);
    for (const char* bad : {"crew, crew", "crew numbers", "sails", "crew,,ship"}) {
        const ComfortParse p = parse_comfort_settings("battle_panel_own = " + std::string{bad} + "\n");
        INFO(bad);
        CHECK(p.warnings.size() == 1);
        CHECK(p.settings == silent_file_config().comfort);
    }
    CHECK(parse_comfort_settings("battle_panel_target = initiative\n").warnings.size() == 1);  // not of that side
    // One tile beside the ship always stays, and a picture is never a tab.
    const ComfortParse none = parse_comfort_settings("battle_panel_own = ship tab\n");
    CHECK(tiles_text(none.settings.comforts.battle_panel.own).starts_with("ship, weapons"));
}

TEST_CASE("configuration file: the windows of a battle's panel become its tiles", "[core][config][older]") {
    const auto read = [](std::string_view text) { return parse_config(text).config.comfort.comforts; };
    const ComfortFeatures standard = silent_file_config().comfort.comforts;
    CHECK(read("battle_crew = true\nbattle_window_order = crew, target_crew\n") == standard);
    ComfortFeatures some = standard;
    some.battle_panel.own[2].as = TileState::hidden;     // crew
    some.battle_panel.target[1].as = TileState::hidden;  // weapons
    CHECK(read("battle_crew = false\nbattle_target_weapons = false\n") == some);
    // Once the file has the new lines the old ones are over.
    CHECK(read("battle_crew = false\nbattle_panel_own = ship, weapons, crew, systems tab, specials, initiative\n") ==
          standard);
    // All off was the original's panel.
    const std::string off =
        "battle_numbers = off\nbattle_specials = off\nbattle_crew = off\nbattle_ships_to_move = off\n"
        "battle_target_systems = off\nbattle_target_weapons = off\nbattle_target_crew = off\n";
    CHECK_FALSE(read(off).battle_tiles);
    CHECK(read(off).battle_panel == BattlePanelTiles{});
    // What the program writes says the same without the old lines.
    const PlayerConfig old = parse_config("battle_crew = false\n").config;
    CHECK(parse_config(update_config("battle_crew = false\n", old)).config == old);
}

TEST_CASE("configuration file: optional and repeated keys come and go", "[core][config]") {
    const std::string fresh = format_config({});
    const PlayerConfig c = changed_config();
    const std::string full = update_config(fresh, c);
    CHECK(parse_config(full).config == c);
    CHECK(count(full, "\nbuild_list = ") == 2);
    CHECK(has(full, "\nkey_colonies = X, none\n"));

    PlayerConfig fewer = c;
    fewer.comfort.build_lists.pop_back();
    fewer.comfort.keys = {};
    fewer.comfort.last_rules_remake.reset();
    const std::string less = update_config(full, fewer);
    CHECK(parse_config(less).config == fewer);
    CHECK(count(less, "\nbuild_list = ") == 1);
    CHECK(count(less, "key_colonies =") == 1);  // the line that shows the program's own keys

    CHECK(update_config(full, {}) == fresh);

    // The last of two lines counts, also after a change.
    PlayerConfig loud;
    loud.comfort.music_volume = 7;
    CHECK(parse_config(update_config("music_volume = 1\nmusic_volume = 2\n", loud)).config == loud);
    // No line end at the end of the file, and a byte order mark at its start.
    const std::string odd = update_config("\xEF\xBB\xBFmusic_volume = 7", loud);
    CHECK(odd.starts_with("\xEF\xBB\xBF## OpenMOO2: "));
    CHECK(has(odd, "\nmusic_volume = 7\n"));
    CHECK(parse_config(odd).config == loud);
}

TEST_CASE("configuration file: the list of changes for the log holds no text of the player", "[core][config]") {
    CHECK(changed_settings({}).empty());
    const std::vector<std::string> changed = changed_settings(changed_config());
    CHECK(std::ranges::find(changed, "mode = classic") != changed.end());
    CHECK(std::ranges::find(changed, "build_list: 2 lines") != changed.end());
    CHECK(std::ranges::none_of(changed, [](const std::string& s) { return has(s, "One"); }));
}

TEST_CASE("configuration file: every key the key page can bind reads back", "[core][config]") {
    std::string codes = "+-,./";
    for (char c = 'a'; c <= 'z'; ++c) {
        codes += c;
    }
    for (const char code : codes) {
        for (const bool shift : {false, true}) {
            for (const std::size_t slot : {std::size_t{0}, std::size_t{1}}) {
                PlayerConfig c;
                c.comfort.keys.keys[1] = {KeyChord{}, KeyChord{}};
                c.comfort.keys.keys[1].at(slot) = key_of(code, shift);
                const ConfigParse back = parse_config(format_config(c));
                INFO("key " << key_chord_name(key_of(code, shift)) << " in place " << slot);
                CHECK(back.warnings.empty());
                CHECK(back.config.comfort.keys == c.comfort.keys);
            }
        }
    }
}

// #2230: what stands after the second key must not go without a word; the first two stay in force.
TEST_CASE("configuration file: a line with three keys counts with its first two, and says so (#2230)",
          "[core][config]") {
    CHECK(parse_config("key_colonies = ,, Shift+,,\n").warnings.empty());
    const ConfigParse three = parse_config("key_colonies = c, F2\nkey_colonies = z, F3, x\n");
    REQUIRE(three.mistakes.size() == 1);
    CHECK(three.mistakes.front().line == 2);
    CHECK(three.mistakes.front().more_keys);
    CHECK(three.config.comfort.keys == parse_config("key_colonies = z, F3\n").config.comfort.keys);
}

TEST_CASE("config file: only what the program has changed goes into a file others may have changed (#1113)",
          "[core][config]") {
    PlayerConfig known;
    known.comfort.music_volume = 40;
    PlayerConfig now = known;
    now.comfort.effects_volume = 5;
    // Somebody has changed two other settings and a comment meanwhile.
    const std::string text = "# new\nmusic_volume = 12\neffects_volume = 100\nskip_intro = true\nmine = 1\n";
    const PlayerConfig read = parse_config(update_config(text, known, now, {})).config;
    CHECK(read.comfort.music_volume == 12);
    CHECK(read.comfort.effects_volume == 5);
    CHECK(read.comfort.skip_intro);
    CHECK(has(update_config(text, known, now, {}), "\n# new\nmusic_volume = 12\n"));
    CHECK(has(update_config(text, known, now, {}), "\nmine = 1\n"));
    // What the file does not have comes from the program: a file that was emptied gets everything back.
    CHECK(parse_config(update_config("", known, now, {})).config == now);
    // A program that could not read the file at its start keeps what an old line of the file stands for.
    PlayerConfig old = silent_file_config();
    old.comfort.music_volume = 3;
    const std::string first = "battle_crew = false\n";
    const PlayerConfig meant = parse_config(first).config;
    CHECK_FALSE(meant == PlayerConfig{});
    const PlayerConfig after = parse_config(update_config(first, silent_file_config(), old, {})).config;
    CHECK(after.comfort.music_volume == 3);
    PlayerConfig wanted = meant;
    wanted.comfort.music_volume = 3;
    CHECK(after == wanted);
}
