// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The notice about lines of the settings file that are not understood (#1092): its words, and that it comes once.
#include "openmoo2/app/settings_notice.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/options.hpp"

using namespace openmoo2;

TEST_CASE("settings notice: every line that is not understood is known with its number (#1092)", "[core][config]") {
    const ConfigParse parsed =
        parse_config("# a comment\n[sound]\nmusic_volume = loud\nmusic_volum = 3\n\nodd line\nmusic_volume = 7\n");
    CHECK(parsed.mistakes ==
          std::vector<ConfigMistake>{{.line = 3, .text = "music_volume = loud", .known_setting = true},
                                     {.line = 4, .text = "music_volum = 3"},
                                     {.line = 6, .text = "odd line"}});
    CHECK(parsed.warnings.size() == parsed.mistakes.size());
    CHECK(parse_config(format_config({})).mistakes.empty());
}

TEST_CASE("settings notice: a file full of lines that are not understood keeps the log short (#1092)",
          "[core][config]") {
    std::string text = "music_volume = 7\n";
    for (int line = 0; line < 5000; ++line) {
        text += "odd line\n";
    }
    const ConfigParse parsed = parse_config(text);
    CHECK(parsed.config.comfort.music_volume == 7);
    CHECK(parsed.mistakes.size() == 5000);
    REQUIRE(parsed.warnings.size() == 101);
    CHECK(parsed.warnings[99] == "line 101: 'odd line' is not 'key = value'");
    CHECK(parsed.warnings.back() == "4900 more lines are not understood");
    CHECK(app::settings_notice(parsed.mistakes, "openmoo2.ini", Language::english) ==
          "Lines 2, 3, 4, 5, 6 and 4995 more in openmoo2.ini are not understood. They have no effect.");
}

TEST_CASE("settings notice: the words in both languages (#1092)", "[app][config]") {
    const std::filesystem::path file = std::filesystem::path{"somewhere"} / "openmoo2.ini";
    std::vector<ConfigMistake> m{{.line = 12, .text = "music_volume = loud", .known_setting = true}};
    CHECK(app::settings_notice(m, file, Language::english) ==
          "Line 12 in openmoo2.ini is not understood:\nmusic_volume = loud\nThe default applies.");
    CHECK(app::settings_notice(m, file, Language::german) ==
          "Zeile 12 in openmoo2.ini wird nicht verstanden:\nmusic_volume = loud\nEs gilt der Standardwert.");
    m.front() = {.line = 4, .text = "\x1B[31m" + std::string(500, 'x')};
    const std::string odd = app::settings_notice(m, file, Language::english);
    CHECK(odd.find('\x1B') == std::string::npos);
    CHECK(odd.size() < 200);
    CHECK(odd.ends_with("It has no effect."));
    m = {{.line = 3, .known_setting = true}, {.line = 12, .known_setting = true}};
    CHECK(app::settings_notice(m, file, Language::english) ==
          "Lines 3 and 12 in openmoo2.ini are not understood. The defaults apply to their settings.");
    m.back().known_setting = false;
    CHECK(app::settings_notice(m, file, Language::english) ==
          "Lines 3 and 12 in openmoo2.ini are not understood. The defaults apply to the settings among them, the "
          "other lines have no effect.");
    CHECK(app::settings_notice(m, file, Language::german)
              .ends_with("die \xC3\xBC"
                         "brigen Zeilen haben keine Wirkung."));
    m.front().known_setting = false;
    CHECK(app::settings_notice(m, file, Language::english) ==
          "Lines 3 and 12 in openmoo2.ini are not understood. They have no effect.");
    m = {{.line = 3}, {.line = 5}, {.line = 7}, {.line = 9}, {.line = 11}, {.line = 13}, {.line = 15}};
    CHECK(app::settings_notice(m, file, Language::german) ==
          "Die Zeilen 3, 5, 7, 9, 11 und 2 weitere in openmoo2.ini werden nicht verstanden. Sie haben keine Wirkung.");
    CHECK(app::settings_notice({}, file, Language::english).empty());
    // #2230: a key line with too many keys is understood in part, and the words say so.
    m = {{.line = 8, .text = "key_colonies = C, F2, X", .known_setting = true, .more_keys = true}};
    CHECK(app::settings_notice(m, file, Language::english) ==
          "Line 8 in openmoo2.ini names more than two keys:\nkey_colonies = C, F2, X\nThe first two count.");
    CHECK(app::settings_notice(m, file, Language::german) ==
          "Zeile 8 in openmoo2.ini nennt mehr als zwei Tasten:\nkey_colonies = C, F2, X\nEs gelten die ersten "
          "beiden.");
    m.push_back({.line = 9, .text = "odd line"});
    CHECK(app::settings_notice(m, file, Language::english) ==
          "Line 9 in openmoo2.ini is not understood:\nodd line\nIt has no effect.\n"
          "Line 8 in openmoo2.ini names more than two keys:\nkey_colonies = C, F2, X\nThe first two count.");
}

TEST_CASE("settings notice: a value behind a # in both languages (#1060)", "[app][config]") {
    const std::filesystem::path file = "openmoo2.ini";
    const ConfigMistake off{.line = 7, .text = "#music_volume = 40", .known_setting = true, .switched_off = true};
    std::vector<ConfigMistake> m{off};
    CHECK(app::settings_notice(m, file, Language::english) ==
          "Line 7 in openmoo2.ini has a # in front, so the default applies:\n#music_volume = 40\nTake the # away if it "
          "is to apply.");
    CHECK(app::settings_notice(m, file, Language::german) ==
          "Vor Zeile 7 in openmoo2.ini steht ein #, deshalb gilt der Standardwert:\n#music_volume = 40\nNimm das # "
          "weg, wenn sie gelten soll.");
    m = {off, {.line = 9, .text = "odd line"}, off};
    m.back().line = 12;
    CHECK(app::settings_notice(m, file, Language::english) ==
          "Line 9 in openmoo2.ini is not understood:\nodd line\nIt has no effect.\nLines 7 and 12 in openmoo2.ini "
          "have a # in front, so they do not apply. Take the # away if they are to apply.");
    CHECK(app::settings_notice(m, file, Language::german)
              .ends_with("\nVor den Zeilen 7 und 12 in openmoo2.ini steht ein #, deshalb gelten sie nicht. Nimm das # "
                         "weg, wenn sie gelten sollen."));
}

TEST_CASE("settings notice: once for each change of the lines (#1092)", "[app][config]") {
    const std::filesystem::path dir = test::unique_root("settings-notice");
    std::filesystem::create_directories(dir);
    const std::filesystem::path told = dir / "not-there-yet" / "settings-notice.txt";
    std::vector<ConfigMistake> m{{.line = 12, .text = "music_volume = loud", .known_setting = true}};
    CHECK(app::settings_notice_due(m, told));
    CHECK(app::settings_notice_due(m, told));  // asking alone is not telling
    app::settings_notice_shown(m, told);
    CHECK_FALSE(app::settings_notice_due(m, told));
    m.front().line = 40;  // new lines above it
    CHECK_FALSE(app::settings_notice_due(m, told));
    m.push_back({.line = 41, .text = "odd line"});
    CHECK(app::settings_notice_due(m, told));
    app::settings_notice_shown(m, told);
    CHECK_FALSE(app::settings_notice_due({}, told));  // all repaired: forgotten
    CHECK_FALSE(std::filesystem::exists(told));
    CHECK(app::settings_notice_due(m, told));
    CHECK_FALSE(app::settings_notice_due(m, {}));  // a run without a folder of the player
}

TEST_CASE("settings notice: Classic says nothing and leaves no trace, as a run by a machine (#1092)",
          "[app][config][classic]") {
    const std::filesystem::path dir = test::unique_root("settings-notice-classic");
    std::filesystem::create_directories(dir);
    const std::filesystem::path file = dir / "openmoo2.ini";
    const std::filesystem::path told = dir / "settings-notice.txt";
    const std::vector<ConfigMistake> m{{.line = 12, .text = "music_volume = loud", .known_setting = true}};
    app::Options player;  // only asked; no program starts
    app::Options machine;
    machine.headless = true;
    CHECK_FALSE(app::settings_notice_at_start(player, true, m, file, dir).waits);
    CHECK_FALSE(app::settings_notice_at_start(machine, false, m, file, dir).waits);
    CHECK_FALSE(app::settings_notice_at_start(player, false, m, {}, dir).waits);  // no settings file
    CHECK_FALSE(app::settings_notice_at_start(player, false, {}, file, dir).waits);
    CHECK(std::filesystem::is_empty(dir));
    const app::SettingsNotice remake = app::settings_notice_at_start(player, false, m, file, dir);
    CHECK(remake.waits);
    CHECK(remake.told == told);
    // What the Remake has said stays known while Classic is played, with and without the mistake.
    app::settings_notice_shown(m, told);
    CHECK_FALSE(app::settings_notice_at_start(player, true, m, file, dir).waits);
    CHECK_FALSE(app::settings_notice_at_start(player, true, {}, file, dir).waits);
    CHECK(std::filesystem::exists(told));
    CHECK_FALSE(app::settings_notice_at_start(player, false, m, file, dir).waits);
}
