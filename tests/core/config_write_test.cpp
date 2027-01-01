// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A settings file written anew (#601, #1060): nothing of the player is lost, whatever stands where, and the place of
// every key. tests/core/old_configs holds the files as older versions of the program wrote them, with their defaults.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "older_program.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/setting_places.hpp"

using namespace openmoo2;
using State = RefreshedConfig::State;

namespace {

std::string old_file(std::string_view name) {
    std::ifstream in(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "tests" / "core" / "old_configs" / name,
                     std::ios::binary);
    REQUIRE(in.good());
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::erase(text, '\r');
    return text;
}

std::vector<std::string> lines_of(std::string_view text) {
    std::vector<std::string> out;
    while (!text.empty()) {
        const auto end = std::min(text.find('\n'), text.size());
        std::string line{text.substr(0, end)};
        std::erase(line, '\r');
        out.push_back(std::move(line));
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

std::string text_of(const std::vector<std::string>& lines, std::string_view end = "\n") {
    std::string out;
    for (const std::string& line : lines) {
        out += line;
        out += end;
    }
    return out;
}

bool has(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}

std::string replaced(std::string text, std::string_view from, std::string_view to) {
    const auto at = text.find(from);
    INFO(from);
    REQUIRE(at != std::string::npos);
    return text.replace(at, from.size(), to);
}

// The new file of an old one, checked: same values, stable, a second time nothing to do.
std::string put_in_order(const std::string& old) {
    const RefreshedConfig r = refresh_config(old);
    INFO(r.problem);
    REQUIRE(r.state == State::done);
    CHECK(parse_config(r.text).config == parse_config(old).config);
    CHECK(refresh_config(r.text).state == State::up_to_date);
    CHECK(update_config(r.text, parse_config(old).config) == r.text);  // complete
    return r.text;
}

}  // namespace

TEST_CASE("setting places: every key has one, every place a key, headings are unique", "[core][config]") {
    std::set<std::string_view> placed;
    std::vector<std::string> sections;
    std::map<std::string, std::string> heading_section;
    for (const ConfigKeyInfo& k : config_keys()) {
        INFO("setting without a line in core/setting_places.hpp: " << k.key);
        const std::size_t at = setting_place(k.key);
        REQUIRE(at != kNoSettingPlace);
        CHECK(kSettingPlaces[at].section == k.section);
        CHECK(kSettingPlaces[at].heading == k.heading);
        placed.insert(kSettingPlaces[at].key);
        if (sections.empty() || sections.back() != k.section) {
            sections.push_back(k.section);
        }
        if (!k.heading.empty()) {
            CHECK(heading_section.try_emplace(k.heading, k.section).first->second == k.section);
        }
    }
    CHECK(sections == std::vector<std::string>{"graphics", "sound", "gameplay", "controls", "interface",
                                               "accessibility", "program", "log", "remembered"});
    for (const SettingPlace& p : kSettingPlaces) {
        INFO(p.key);
        // Keys of older versions are only read; rows that open a window are no lines of the file.
        CHECK((placed.contains(p.key) || p.no_row.ends_with("only read") || is_window_row(p.key)));
    }
    CHECK(setting_place("no_such_key") == kNoSettingPlace);
    CHECK(setting_place("key_no_such_action") == kNoSettingPlace);
}

TEST_CASE("older files: one nobody touched becomes the file of today", "[core][config][older]") {
    // widescreen = crisp was changed for new players only (#1055).
    const std::string today = format_config(silent_file_config());
    CHECK(put_in_order(old_file("2026-12-24.txt")) == today);
    CHECK(has(today, "\nwidescreen = crisp\n"));
    CHECK(has(format_config({}), "\n#widescreen = fill\n"));
    // An older file without the line gets it with the value it had.
    CHECK(put_in_order(replaced(old_file("2026-12-24.txt"), "\nwidescreen = crisp\n", "\n")) == today);
    // The first version had `fullscreen`: its default goes, `true` stays with a word about it.
    const std::string first = old_file("2026-12-23.txt");
    CHECK(put_in_order(first) == today);
    CHECK(has(put_in_order(replaced(first, "\nfullscreen = false\n", "\nfullscreen = true\n")),
              "\n## Older form of start_as: true still counts, false is passed over. You can delete this line.\n"
              "fullscreen = true\n"));
    // A window of a battle that was switched off is a hidden tile; both lines stand there.
    const std::string crew =
        put_in_order(replaced(old_file("2026-12-24.txt"), "battle_crew = true", "battle_crew = false"));
    CHECK(has(crew, "\nbattle_crew = false\n"));
    CHECK(has(crew, "\nbattle_panel_own = ship, weapons, crew hidden, systems tab, specials, initiative\n"));
    // And once the player shows it again the old line is over.
    const PlayerConfig shown = [&] {
        PlayerConfig c = parse_config(crew).config;
        c.comfort.comforts.battle_panel = {};
        return c;
    }();
    CHECK(parse_config(update_config(crew, shown)).config == shown);
    CHECK(has(update_config(crew, shown), "\n#battle_panel_own = "));
}

TEST_CASE("older files: the player's comments and unknown lines stay with their setting", "[core][config][older]") {
    std::string old = old_file("2026-12-24.txt");
    old = replaced(old, "# OpenMOO2: all settings", "# My own file\n\n# OpenMOO2: all settings");
    old = replaced(old, "music_volume = 100", "# not so loud\n  Music_Volume=35\n; was 50\n\neffects_volume = 1");
    old = replaced(old, "\n[map]\n", "\n# maps are nice\n[map]\n");
    old = replaced(old, "quick_save = true", "quick_save = off\nfuture_thing = 7\nwhat is this");
    old = replaced(old, "# Tab: the next colony that builds nothing.", "# Tab: my own words, the next colony.");
    old = replaced(old, "#key_planets = P, F3", "#key_planets = X, F3");
    old = replaced(old, "#key_fleets = F, F4", "#key_fleets = F, F4\nkey_fleets = Y, none");
    old = replaced(
        old, "#build_list = ", "build_list = every | 1 2 | One\n# second\nbuild_list = none | 3 | Two\n#build_list = ");
    old = replaced(old, "\n[remembered]\n", "\n[mods]\n; about it\nshiny = yes\n\nvsync = false\n\n[remembered]\n");
    old += "vsync = nonsense\n# the last word\n";
    const std::string now = put_in_order(old);
    CHECK(has(now, "\n\n# My own file\n\n[graphics]\n"));
    CHECK(has(now, "Example: music_volume = 40\n# not so loud\n  Music_Volume=35\n; was 50\n\n"));
    CHECK(has(now, "Example: effects_volume = 80\neffects_volume = 1\neffects_volume = 100\n"));
    CHECK(has(now, "# maps are nice\n#overlay_scan_range = false\n"));
    CHECK(has(now, "\nquick_save = off\nfuture_thing = 7\nwhat is this\n"));
    CHECK(has(now, "# Tab: my own words, the next colony."));
    CHECK(has(now, "\n## Planets. Default: P, F3.\n#key_planets = P, F3\n#key_planets = X, F3\n"));
    CHECK(has(now, "\nkey_fleets = Y, none\n"));
    CHECK(has(now, "\nbuild_list = every | 1 2 | One\n# second\nbuild_list = none | 3 | Two\n"));
    CHECK(has(now, "\nvsync = true\nvsync = false\nvsync = nonsense\n"));
    CHECK(has(now, "\n# the last word\n"));
    CHECK(now.ends_with("this version does not know.\n[mods]\n; about it\nshiny = yes\n"));
    CHECK_FALSE(has(now, "[map]"));
    CHECK_FALSE(parse_config(now).config.program.vsync);
}

// #2223: pasted text can bring the line end of an old Mac into a file that has other ones.
TEST_CASE("config file: a carriage return alone ends a line in a file with other line ends (#2223)", "[core][config]") {
    const std::string pasted = "[sound]\r\n# mine\nmusic_volume = 20\rmy_line = 5\reffects_volume = 30\n";
    const auto text = config_text(pasted);
    REQUIRE(text);
    CHECK(*text == "[sound]\r\n# mine\nmusic_volume = 20\nmy_line = 5\neffects_volume = 30\n");
    const PlayerConfig read = parse_config(*text).config;
    CHECK(read.comfort.music_volume == 20);
    CHECK(read.comfort.effects_volume == 30);
    // A run of them before a line feed is one end, as before; a last one ends the last line.
    CHECK(config_text("a = 1\r\r\nb = 2\r") == std::optional<std::string>{"a = 1\r\r\nb = 2\n"});
    // The lines are counted the same way.
    CHECK(first_line_not_utf8("a\rb\r\n\xE4\n") == 3);
    CHECK(first_line_not_utf8("a\r\r\n\xE4\n") == 2);
}

TEST_CASE("older files: line ends, a byte order mark and files made by hand", "[core][config][older]") {
    const std::string windows = text_of(lines_of(old_file("2026-12-24.txt")), "\r\n");
    CHECK(put_in_order(windows) == text_of(lines_of(format_config(silent_file_config())), "\r\n"));
    CHECK(put_in_order("\xEF\xBB\xBF" + windows).starts_with("\xEF\xBB\xBF## OpenMOO2"));
    // Mixed ends: the bytes of the player's lines stay.
    const std::string mixed = put_in_order("[window]\nvsync = off\r\n# mine\r\n");
    CHECK(has(mixed, "\nvsync = off\r\n# mine\r\n"));

    // No sections, no line end at the end, the text of the player at the top.
    const std::string by_hand = put_in_order("# mine\n\nmusic_volume = 7\nmode = classic");
    CHECK(has(by_hand, "\n\n# mine\n\n[graphics]\n"));
    CHECK(has(by_hand, "\nmusic_volume = 7\n"));
    CHECK(by_hand.ends_with("network_hint_read = false\n"));
    // Two signs were the player's until now; from now on they are the program's.
    CHECK(has(put_in_order("## mine\nmusic_volume = 7\n"), "\n# ## mine\nmusic_volume = 7\n"));

    // Nothing to write, or up to date already.
    CHECK(refresh_config("").state == State::nothing);
    CHECK(refresh_config("# only words\n\nunknown = 1\n").state == State::nothing);
    CHECK(refresh_config(format_config({})).state == State::up_to_date);
    // A copy is kept when something of the old file is gone; the player's own lines are all in the new one.
    CHECK_FALSE(refresh_config("[sound]\n# mine\nmusic_volume = 7\nfuture = 1\n").copy);
    CHECK(refresh_config("[sound]\nvoice_volume = 100\n").copy);
    CHECK_FALSE(refresh_config(replaced(format_config({}), "\n## Music.\n", "\n## Other words.\n")).copy);
    // In doubt it stays as it is.
    const RefreshedConfig odd = refresh_config(std::string("[window]\nvsync = off\n") + '\0' + "\n");
    CHECK(odd.state == State::refused);
    CHECK_FALSE(odd.problem.empty());
    CHECK(odd.text.empty());
}

TEST_CASE("older files: an older program that adds its section again is put right", "[core][config][older]") {
    const std::string now = format_config({}) + "\n[window]\n# The window and the picture.\n\nfullscreen = true\n";
    const std::string again = put_in_order(now);
    CHECK_FALSE(has(again, "[window]"));
    CHECK(parse_config(again).config.program.old_fullscreen);
}

// Files as nobody would write them: nothing may get lost, whatever stands where.
TEST_CASE("older files: every line survives in a thousand disordered files", "[core][config][older]") {
    std::mt19937 random(601);  // NOLINT(cert-msc51-cpp,bugprone-random-generator-seed): the same files every time
    const auto pick = [&random](std::size_t n) { return static_cast<std::size_t>(random() % n); };
    const std::array<std::vector<std::string>, 3> bases{
        lines_of(old_file("2026-12-24.txt")), lines_of(old_file("2026-12-25.txt")), lines_of(format_config({}))};
    const std::vector<ConfigKeyInfo> keys = config_keys();
    const test::OlderProgram older(old_file("2026-12-25.txt"));
    for (int round = 0; round < 1000; ++round) {
        // A piece of a file, old or of this version, in which lines are missing, moved and put in between.
        const std::size_t form = static_cast<std::size_t>(round) % bases.size();
        const std::vector<std::string>& base = bases[form];
        std::vector<std::string> lines{"[window]"};
        if (form == 2) {
            lines.insert(lines.begin(), base.front());
        }
        std::vector<std::string> own;
        const std::size_t from = pick(base.size());
        const std::size_t to = std::min(base.size(), from + 1 + pick(80));
        for (std::size_t i = from; i < to; ++i) {
            if (pick(8) != 0) {
                lines.push_back(base[i]);
            }
            const ConfigKeyInfo& key = keys[pick(keys.size())];
            std::string extra;
            switch (pick(16)) {
                case 0:
                    extra = std::format("# mine {} {}", round, i);
                    break;
                case 1:
                    extra = std::format("  ;mine {} {}", round, i);
                    break;
                case 2:
                    extra = std::format("future_{} = {}", i, round);
                    break;
                case 3:
                    extra = std::format("[own {}]", i);
                    break;
                case 4:
                    extra = std::format("{}  =  {}", key.key, key.example);
                    break;
                case 5:
                    extra = std::format("{} = nonsense {}", key.key, i);
                    break;
                case 6:
                    lines.emplace_back();
                    break;
                case 7:
                    extra = std::format("#{} = mine {}", key.key, i);
                    break;
                default:
                    break;
            }
            if (!extra.empty()) {
                lines.push_back(extra);
                own.push_back(extra);
            }
        }
        const std::string old = text_of(lines, round % 2 == 0 ? "\n" : "\r\n");
        const RefreshedConfig r = refresh_config(old);
        INFO("round " << round << ": " << r.problem << "\n" << old);
        REQUIRE(r.state == State::done);
        REQUIRE(parse_config(r.text).config == parse_config(old).config);
        const auto has_all = [&own](std::string_view text) {
            std::vector<std::string> now = lines_of(text);
            for (const std::string& line : own) {
                INFO(line);
                const auto at = std::ranges::find(now, line);
                REQUIRE(at != now.end());
                now.erase(at);
            }
        };
        has_all(r.text);
        const RefreshedConfig again = refresh_config(r.text);
        INFO("written:\n" << r.text << "\nwritten again:\n" << again.text);
        REQUIRE(again.state == State::up_to_date);
        if (round % 5 == 0) {  // and with a program of before in between
            const std::string between = older.save(text_of(lines_of(r.text), "\n"));
            const RefreshedConfig back = refresh_config(between);
            INFO("between:\n" << between << "\nback:\n" << back.text);
            REQUIRE(back.state == State::done);
            REQUIRE(parse_config(back.text).config == parse_config(r.text).config);
            has_all(back.text);
        }
    }
}

TEST_CASE("configuration file: a missing setting comes back under its heading", "[core][config]") {
    const std::string whole = format_config({});
    // One key, the first of a heading, and a whole heading.
    const auto without = [&whole](std::string_view from, std::string_view to) {
        const auto a = whole.find(from);
        const auto b = whole.find(to, a);
        REQUIRE(a != std::string::npos);
        REQUIRE(b != std::string::npos);
        return whole.substr(0, a) + whole.substr(b);
    };
    CHECK(update_config(without("## Speed of blinking", "## Animated scenes"), {}) == whole);
    CHECK(update_config(without("## Speed of the fades", "## Speed of blinking"), {}) == whole);
    CHECK(update_config(without("## --- Movement ---", "## --- Films ---"), {}) == whole);
    CHECK(update_config(without("## Colonies list: population", "## Colonies list: how much"), {}) == whole);
}
