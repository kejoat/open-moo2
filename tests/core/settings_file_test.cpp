// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The settings file shows what the player changed (#1060, #1134, docs/design/settings-file.md): untouched settings
// behind a '#', over versions with other defaults, with files of older versions and with an older program between.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "older_program.hpp"
#include "openmoo2/core/config_file.hpp"

using namespace openmoo2;
using State = RefreshedConfig::State;

namespace {

constexpr std::array<const char*, 5> kOldFiles{"settings-2026-12-22.txt", "2026-12-23.txt", "2026-12-24.txt",
                                               "2026-12-25.txt", "2026-12-26.txt"};

std::string old_file(std::string_view name) {
    std::ifstream in(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "tests" / "core" / "old_configs" / name,
                     std::ios::binary);
    REQUIRE(in.good());
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::erase(text, '\r');
    return text;
}

bool has(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}

std::string replaced(std::string text, std::string_view from, std::string_view to) {
    const auto at = text.find(from);
    INFO("'" << from << "' in\n" << text);
    REQUIRE(at != std::string::npos);
    return text.replace(at, from.size(), to);
}

// The explanation of effects_volume.
constexpr std::string_view kEffectsText = "## Sound effects; in Classic also clicks and videos.";

// The file as this version writes it; a second time there is nothing to do.
std::string brought_up_to_date(const std::string& text) {
    const RefreshedConfig r = refresh_config(text);
    INFO(r.problem << "\n" << text);
    REQUIRE((r.state == State::done || r.state == State::up_to_date));
    const std::string now = r.state == State::done ? r.text : text;
    INFO("written:\n" << now);
    CHECK(parse_config(now).config == parse_config(text).config);
    const RefreshedConfig again = refresh_config(now);
    INFO("written again:\n" << again.text);
    CHECK(again.state == State::up_to_date);
    return now;
}

std::string line_of(std::string_view key, std::string_view value) {
    return value.empty() ? std::format("{} =", key) : std::format("{} = {}", key, value);
}

// The explanation of a setting as one text without its marks, and where its block begins and ends in the file.
struct Block {
    std::size_t from = 0;
    std::size_t size = 0;
    std::string words;
};
Block block_of(const std::string& text, const ConfigKeyInfo& key) {
    const std::string line = "\n#" + line_of(key.key, key.standard) + "\n";
    INFO(key.key);
    const std::size_t at = text.find(line);
    REQUIRE(at != std::string::npos);
    Block out;
    out.from = text.rfind("\n\n", at) + 2;
    out.size = at + line.size() - out.from;
    for (std::size_t i = out.from; i < at;) {
        const std::size_t end = text.find('\n', i);
        REQUIRE(text.substr(i, 3) == "## ");
        out.words += (out.words.empty() ? "" : " ") + text.substr(i + 3, end - i - 3);
        i = end + 1;
    }
    return out;
}

// The defaults that were changed for new players only, as lines of a file: "widescreen = crisp".
std::vector<std::string> kept_lines() {
    return changed_settings(silent_file_config());
}

// The line that such a setting keeps in the file of a player who has the game already; empty for the others.
std::string kept_line(const ConfigKeyInfo& key) {
    const std::vector<std::string> kept = kept_lines();
    const auto at =
        std::ranges::find_if(kept, [&](const std::string& line) { return line.starts_with(key.key + " = "); });
    return at == kept.end() ? std::string{} : *at;
}

// Today's file for an older one nobody has touched: only those lines are written down, where the old file has them or
// does not name the setting.
std::string today_of_untouched(const std::string& old) {
    std::string text = format_config({});
    for (const ConfigKeyInfo& key : config_keys()) {
        const std::string kept = kept_line(key);
        if (!kept.empty() && (has(old, "\n" + kept + "\n") || !has(old, "\n" + key.key + " ="))) {
            text = replaced(text, "\n#" + line_of(key.key, key.standard) + "\n", "\n" + kept + "\n");
        }
    }
    return text;
}

// Another value a setting may have; empty = it takes no single other one.
std::string other_value(const ConfigKeyInfo& key) {
    return key.key == "build_list" ? "" : key.heading == "Own keys" ? "none, none" : key.example;
}

// Another version's words about a setting, with another default.
std::string words_of_another_version(const ConfigKeyInfo& key, std::string_view standard, std::string_view mark) {
    const std::string_view named = standard.empty() ? "empty" : standard;
    if (key.heading == "Own keys") {
        return std::format("{}Other words. Default: {}.\n", mark, named);
    }
    return std::format("{}Values: {}. Default: {}. Example: {}\n{}Only in the Remake.\n", mark, key.values, named,
                       line_of(key.key, key.standard), mark);
}

// A file with everything a player can have in it, as this version writes it.
std::string players_file() {
    PlayerConfig c;
    c.program.vsync = false;
    c.program.data_dir = "D:\\Games\\mine";
    c.comfort.music_volume = 35;
    c.comfort.last_rules_remake = std::vector<std::string>{"fix.a.b", "fix.c.d"};
    c.comfort.build_lists = {{.name = "One", .items = {1, 2}}, {.name = "Two", .items = {3}}};
    c.comfort.keys.keys[1] = {key_of('x'), KeyChord{}};
    std::string text = format_config(c);
    text = replaced(text, "\n[graphics]\n", "\n# My own file\n; since May\n\n[graphics]\n");
    text = replaced(text, "\nmusic_volume = 35\n",
                    "\n# quieter at night\nmusic_volume = 35\n; was 50\nfuture_thing = 7\n");
    text = replaced(text, "\n#effects_volume = auto\n", "\n#effects_volume = auto\n; loud enough\n");
    text = replaced(text, "\n#fade_speed = 100\n", "\nfade_speed = 100\n");               // the default, by hand
    text = replaced(text, "\n#run_limit = 20\n", "\n#run_limit = 20\n#run_limit = 7\n");  // switched off
    text += "\n[mods]\n; about it\nshiny = yes\n";
    text = brought_up_to_date(text);
    for (const char* mine :
         {"\n# My own file\n; since May\n", "\n# quieter at night\nmusic_volume = 35\n; was 50\nfuture_thing = 7\n",
          "\n#effects_volume = auto\n; loud enough\n", "\nfade_speed = 100\n", "\n#run_limit = 20\n#run_limit = 7\n",
          "\n[mods]\n; about it\nshiny = yes\n", "\nvsync = false\n", "\nkey_colonies = X, none\n",
          "\nbuild_list = none | 1 2 | One\n", "\nlast_rules_remake = fix.a.b, fix.c.d\n",
          "\ndata_dir = D:\\Games\\mine\n"}) {
        INFO(mine << " in\n" << text);
        CHECK(has(text, mine));
    }
    return text;
}

}  // namespace

TEST_CASE("settings file: a new one shows every setting behind a # with its real default", "[core][config]") {
    const std::string text = format_config({});
    CHECK(refresh_config(text).state == State::up_to_date);
    CHECK(parse_config(text).config == PlayerConfig{});
    CHECK(text.starts_with("## OpenMOO2: "));
    for (const ConfigKeyInfo& key : config_keys()) {
        INFO(key.key);
        CHECK_FALSE(has(text, std::format("\n{} =", key.key)));
        // The explanation says the default, and that is the one that counts.
        const std::string words = block_of(text, key).words;
        const std::size_t at = words.find("Default: ");
        REQUIRE(at != std::string::npos);
        CHECK(words.find("Default: ", at + 1) == std::string::npos);
        CHECK(words.substr(at + 9).starts_with(std::format("{}.", key.standard.empty() ? "empty" : key.standard)));
        const ConfigParse taken = parse_config("## Values: some.\n" + line_of(key.key, key.standard) + "\n");
        CHECK(taken.warnings.empty());
        if (key.key != "last_rules_classic") {  // chosen is something else there than never chosen
            CHECK(changed_settings(taken.config).empty());
        }
    }
}

TEST_CASE("settings file: its head explains how it works, and what it says is so", "[core][config]") {
    const std::string fresh = format_config({});
    const std::string head = fresh.substr(0, fresh.find("\n\n") + 1);
    CHECK(std::ranges::count(head, '\n') <= 20);
    std::size_t from = 0;
    for (std::size_t end = head.find('\n'); end != std::string::npos; from = end + 1, end = head.find('\n', from)) {
        const std::string line = head.substr(from, end - from);
        INFO(line);
        CHECK(line.starts_with("##"));
        CHECK(line.size() <= 111);
        CHECK(std::ranges::all_of(line, [](char c) { return c >= ' ' && c <= '~'; }));
    }
    // Its two example lines are lines of this file.
    CHECK(has(head, "\n##   #music_volume = auto "));
    CHECK(has(fresh, "\n#music_volume = auto\n"));
    CHECK(has(head, "\n##   music_volume = 40 "));
    CHECK(has(head, "\n##   ; quieter at night\n"));  // a note on a line of its own
    CHECK(has(head, "openmoo2-old.ini"));
    // "Take the # away, write your value"; "delete your line, the game writes the line with the # again".
    const std::string mine = replaced(fresh, "\n#music_volume = auto\n", "\nmusic_volume = 40\n");
    CHECK(parse_config(mine).config.comfort.music_volume == 40);
    CHECK(brought_up_to_date(mine) == mine);
    CHECK(brought_up_to_date(replaced(mine, "\nmusic_volume = 40\n", "\n")) == fresh);
    CHECK(brought_up_to_date(replaced(fresh, "\n#music_volume = auto\n", "\n")) == fresh);
    // Every older file gets it instead of its own.
    for (const char* name : kOldFiles) {
        CHECK(brought_up_to_date(old_file(name)).starts_with(head + "\n[graphics]\n"));
    }
    CHECK(brought_up_to_date(replaced(fresh, "HOW THIS FILE WORKS", "How it worked in another version")) == fresh);
}

TEST_CASE("settings file: a note with two signs is not lost", "[core][config]") {
    const std::string fresh = format_config({});
    // Beside an explanation, below a setting, on its own, in a section of the player, and a line switched off twice.
    std::string text = replaced(fresh, "\n#music_volume = auto\n",
                                "\n## quiet at night\n##music_volume = 40\n#music_volume = auto\n## was 50\n");
    text = replaced(text, "\n" + std::string{kEffectsText} + "\n",
                    "\n## on its own\n\n" + std::string{kEffectsText} + "\n");
    text += "\n[mods]\n## about it\nshiny = yes\n";
    const std::string now = brought_up_to_date(text);
    for (const char* note : {"\n# ## quiet at night\n", "\n# ##music_volume = 40\n", "\n# ## was 50\n",
                             "\n# ## on its own\n", "\n[mods]\n# ## about it\nshiny = yes\n"}) {
        INFO(note);
        CHECK(has(now, note));
    }
    CHECK(parse_config(now).config == PlayerConfig{});
    CHECK_FALSE(has(now, "# ## Values"));
    // Words that look like the program's: a heading, a default, a line of values.
    for (const char* mine : {"## --- my night settings ---\n## quieter\n", "## Default: 100 is too loud.\n",
                             "## Values: 40 at night\n## 70 at day\n"}) {
        INFO(mine);
        for (const std::string& with :
             {replaced(fresh, "\n" + std::string{kEffectsText} + "\n",
                       "\n" + std::string{mine} + "\n" + std::string{kEffectsText} + "\n"),
              replaced(fresh, "\n#music_volume = auto\n", "\n" + std::string{mine} + "#music_volume = auto\n")}) {
            const std::string kept = brought_up_to_date(with);
            std::string_view rest = mine;
            while (!rest.empty()) {
                CHECK(has(kept, "\n# " + std::string{rest.substr(0, rest.find('\n') + 1)}));
                rest.remove_prefix(rest.find('\n') + 1);
            }
        }
    }
    // In a file of another version nobody knows its explanations: what stands inside of one goes with it.
    const std::string other =
        brought_up_to_date(replaced(text, "\n## Speed of blinking", "\n## The speed of blinking"));
    CHECK_FALSE(has(other, "quiet at night"));
    CHECK_FALSE(has(other, "The speed of blinking"));
    for (const char* note : {"\n# ##music_volume = 40\n", "\n# ## was 50\n", "\n# ## on its own\n",
                             "\n[mods]\n# ## about it\nshiny = yes\n"}) {
        INFO(note);
        CHECK(has(other, note));
    }
}

TEST_CASE("settings file: a note in the words of an older version is the player's", "[core][config][older]") {
    // Explanations of versions before; in a file of this form only a program of before writes them.
    const std::string mine = replaced(replaced(format_config({}), "\n#key_research = S, F8\n",
                                               "\n# Music.\n# Only in the Remake.\nkey_research = Y, none\n"),
                                      "\n#vsync = true\n", "\n#vsync = true\n; Music.\n");
    CHECK(brought_up_to_date(mine) == mine);
    for (const char* name : {"2026-12-23.txt", "2026-12-24.txt", "2026-12-25.txt", "2026-12-26.txt"}) {
        CHECK(brought_up_to_date(test::OlderProgram(old_file(name)).save(mine)) == mine);
    }
}

TEST_CASE("settings file: a changed setting keeps the default in its explanation, and its own line", "[core][config]") {
    const std::string fresh = format_config({});
    for (const ConfigKeyInfo& key : config_keys()) {
        INFO(key.key);
        const std::string value = key.key == "build_list" ? key.example : other_value(key);
        const std::string text =
            replaced(fresh, "\n#" + line_of(key.key, key.standard) + "\n", "\n" + line_of(key.key, value) + "\n");
        CHECK(refresh_config(text).state == State::up_to_date);
        const ConfigParse read = parse_config(text);
        CHECK(read.warnings.empty());
        CHECK_FALSE(read.config == PlayerConfig{});
        // The program writes the same when the player chooses it, and the '#' comes back with the default.
        std::string chosen = text;
        if (key.key == "access_colour_sight") {  // its page sets two others
            chosen = replaced(chosen, "\n#access_signs = false\n", "\naccess_signs = true\n");
            chosen = replaced(chosen, "\n#access_line_colours = false\n", "\naccess_line_colours = true\n");
        }
        if (key.key == "access_signs" || key.key == "access_line_colours") {  // one of these alone is an own choice
            chosen = replaced(chosen, "\n#access_colour_sight = normal\n", "\naccess_colour_sight = own\n");
        }
        const std::string written = update_config(fresh, {}, read.config, {});
        CHECK(parse_config(written).config == read.config);
        if (!key.key.starts_with("battle_panel_")) {  // written with every tile of the side
            CHECK(written == chosen);
        }
        CHECK(update_config(text, read.config, {}, {}) == fresh);
    }
}

TEST_CASE("settings file: over two versions with another default every untouched setting gets the new one",
          "[core][config]") {
    const std::string fresh = format_config({});
    int seen = 0;
    for (const ConfigKeyInfo& key : config_keys()) {
        const std::string before = other_value(key);
        if (before.empty() || !kept_line(key).empty()) {  // changed for new players only, see below
            continue;
        }
        INFO(key.key << ": " << before << " before, now " << key.standard);
        const Block block = block_of(fresh, key);
        const auto file = [&](std::string_view line) {
            std::string text = fresh;
            return text.replace(block.from, block.size,
                                "## Words of another version.\n" + words_of_another_version(key, before, "## ") +
                                    std::string{line} + "\n");
        };
        // Untouched: today's default and today's words (#1134).
        const std::string untouched = file("#" + line_of(key.key, before));
        CHECK(parse_config(untouched).config == PlayerConfig{});
        CHECK(parse_config(untouched).mistakes.empty());
        CHECK(brought_up_to_date(untouched) == fresh);
        // Changed there to what is the default now, or by hand to the default of then: both stay.
        for (const std::string& value : {key.standard, before}) {
            const std::string chosen = line_of(key.key, value);
            CHECK(brought_up_to_date(file(chosen)) ==
                  replaced(fresh, "\n#" + line_of(key.key, key.standard) + "\n", "\n" + chosen + "\n"));
        }
        // The same before every setting had its '#'. An own key had no default in its words then.
        if (key.heading != "Own keys" && !key.key.starts_with("last_rules")) {
            const std::string older = std::format("[{}]\n{}", key.section, words_of_another_version(key, before, "# "));
            const std::string then = brought_up_to_date(older + line_of(key.key, before) + "\n");
            CHECK(has(then, "\n#" + line_of(key.key, key.standard) + "\n"));
            CHECK_FALSE(has(then, "\n" + line_of(key.key, before) + "\n"));
            CHECK(parse_config(older + line_of(key.key, before) + "\n").config == silent_file_config());
            CHECK(has(brought_up_to_date(older + line_of(key.key, key.standard) + "\n"),
                      "\n" + line_of(key.key, key.standard) + "\n"));
        }
        ++seen;
    }
    CHECK(seen >= 165);
}

TEST_CASE("settings file: an old default stays where it was changed for new players only (#1055)", "[core][config]") {
    // An older file: with the line, and without it. The player's own Fill stays, too.
    const std::string words = "[graphics]\n# Values: off, crisp or fill. Default: crisp. Example: widescreen = fill\n";
    CHECK(has(brought_up_to_date(words + "widescreen = crisp\n"), "\nwidescreen = crisp\n"));
    CHECK(has(brought_up_to_date("[graphics]\nvsync = false\n"), "\nwidescreen = crisp\n"));
    CHECK(has(brought_up_to_date(words + "widescreen = fill\n"), "\nwidescreen = fill\n"));
    CHECK(has(brought_up_to_date(words + "widescreen = off\n"), "\nwidescreen = off\n"));
    // The version between, which had the new default already.
    CHECK(
        has(brought_up_to_date("[graphics]\n# Values: off, crisp or fill. Default: fill. Example: widescreen = crisp\n"
                               "widescreen = fill\n"),
            "\n#widescreen = fill\n"));
    // A file of this form that still names the old default: from its first writing on the line says so.
    const std::string fresh = format_config({});
    const std::string later = replaced(
        replaced(fresh, "Default: fill. Example: widescreen = crisp", "Default: crisp. Example: widescreen = fill"),
        "\n#widescreen = fill\n", "\n#widescreen = crisp\n");
    CHECK(parse_config(later).config.comfort.widescreen == Widescreen::crisp);
    CHECK(brought_up_to_date(later) == replaced(fresh, "\n#widescreen = fill\n", "\nwidescreen = crisp\n"));
}

// Today's form is a day older than this setting (#1588): a file from between has no line of it and no explanation.
TEST_CASE("settings file: a file of this form without the notice's setting does not know of it (#2316)",
          "[core][config][older]") {
    std::string text = format_config({});
    const std::vector<ConfigKeyInfo> keys = config_keys();
    const auto told = std::ranges::find(keys, "data_language_told", &ConfigKeyInfo::key);
    REQUIRE(told != keys.end());
    const Block block = block_of(text, *told);
    text.erase(block.from, block.size);
    REQUIRE_FALSE(has(text, "data_language_told ="));
    CHECK_FALSE(parse_config(text).config.comfort.data_language_told);
    CHECK(has(brought_up_to_date(text), "\ndata_language_told = false\n"));
    // Who deletes only the line gets the default again: the explanation names the setting.
    const std::string deleted = replaced(format_config({}), "\n#data_language_told = true\n", "\n");
    CHECK(parse_config(deleted).config.comfort.data_language_told);
    CHECK(has(brought_up_to_date(deleted), "\n#data_language_told = true\n"));
    // A new player's file has the line, and the player's own line counts.
    CHECK(parse_config(format_config({})).config.comfort.data_language_told);
    CHECK(parse_config(text + "data_language_told = true\n").config.comfort.data_language_told);
}

TEST_CASE("settings file: an older file nobody touched becomes the file of today", "[core][config][older]") {
    // Only a default that was changed for new players only is written down (S122: the picture width, S146: two keys);
    // every other one that has changed since reaches the player (S126).
    for (const char* name : kOldFiles) {
        INFO(name);
        const std::string today = today_of_untouched(old_file(name));
        CHECK(brought_up_to_date(old_file(name)) == today);
        CHECK(has(today, "\n#turn_warning = true\n"));
        CHECK(refresh_config(old_file(name)).copy);
    }
    CHECK(has(brought_up_to_date(old_file("2026-12-24.txt")), "\nwidescreen = crisp\n"));
    CHECK(has(brought_up_to_date(old_file("2026-12-25.txt")), "\n#widescreen = fill\n"));
    // The version of 2026-12-24 put older files in order: new explanations, old values. In doubt it is the player's.
    CHECK(has(brought_up_to_date("[interface]\n# Values: true or false. Default: true. Example: tooltips = false\n"
                                 "tooltips = false\n"),
              "\ntooltips = false\n"));
}

TEST_CASE("settings file: two keys that are off at first now stay on for whoever has the game already (S132, S146)",
          "[core][config][older]") {
    for (const char* key : {"run_turns", "battle_wait_all"}) {
        INFO(key);
        const std::string on = std::format("\n{} = true\n", key), off = std::format("\n{} = false\n", key);
        const std::string old = old_file("2026-12-25.txt");
        REQUIRE(has(old, on));
        CHECK(has(brought_up_to_date(old), on));
        CHECK(has(brought_up_to_date(replaced(old, on, off)), off));        // switched off there by the player
        CHECK(has(brought_up_to_date("[graphics]\nvsync = false\n"), on));  // a file from before the key
        // The version between had them off at first; a new player has them off.
        REQUIRE(has(old_file("2026-12-26.txt"), off));
        CHECK(has(brought_up_to_date(old_file("2026-12-26.txt")), std::format("\n#{} = false\n", key)));
        CHECK(has(format_config({}), std::format("\n#{} = false\n", key)));
    }
}

TEST_CASE("settings file: every setting the player changed in an older file stays", "[core][config][older]") {
    for (const char* name : kOldFiles) {
        const std::string old = old_file(name);
        const std::string untouched = brought_up_to_date(old);
        int seen = 0;
        for (const ConfigKeyInfo& key : config_keys()) {
            const std::size_t from = old.find(std::format("\n{} =", key.key));
            if (from == std::string::npos) {
                continue;  // switched off there, or not known yet
            }
            const std::size_t end = old.find('\n', from + 1);
            std::string was = old.substr(from + 1, end - from - 1);
            was.erase(was.find_last_not_of(' ') + 1);
            const std::string line =
                line_of(key.key, was == line_of(key.key, key.example) ? key.standard : key.example);
            INFO(name << ": " << was << " -> " << line);
            std::string text = old;
            text.replace(from + 1, end - from - 1, line);
            const std::string now = brought_up_to_date(text);
            const std::string kept = kept_line(key);
            const bool stands = !kept.empty() && has(untouched, "\n" + kept + "\n");
            CHECK(now == replaced(untouched, "\n" + (stands ? kept : "#" + line_of(key.key, key.standard)) + "\n",
                                  "\n" + line + "\n"));
            ++seen;
        }
        CHECK(seen > 70);
    }
}

TEST_CASE("settings file: an older program that writes the new file takes nothing of the player's",
          "[core][config][older]") {
    const std::string mine = players_file();
    for (const char* name : {"2026-12-23.txt", "2026-12-24.txt", "2026-12-25.txt", "2026-12-26.txt"}) {
        const test::OlderProgram older(old_file(name));
        INFO(name);
        // It adds its defaults for everything behind a '#', and remembers a slot.
        const std::string between = older.save(mine, {{"game_last_slot", "4"}});
        INFO("between:\n" << between);
        CHECK(has(
            between,
            "\n# Values: a whole number 0 to 100. Default: 100. Example: effects_volume = 80\neffects_volume = 100\n"));
        CHECK(has(between, "\nwidescreen = crisp\n"));
        CHECK(older.save(between) == between);  // and leaves it at that
        // Back in this version everything is as it was, but for the slot.
        const std::string slot = replaced(mine, "\n#game_last_slot = 0\n", "\ngame_last_slot = 4\n");
        CHECK(brought_up_to_date(between) == slot);
        CHECK(parse_config(between).config == parse_config(slot).config);
        CHECK(parse_config(between).config.comfort.widescreen == Widescreen::fill);
        // The same without a start of this version in between: its first change writes the same file.
        PlayerConfig more = parse_config(slot).config;
        more.comfort.fade_speed = 200;
        CHECK(update_config(between, more) == replaced(slot, "\nfade_speed = 100\n", "\nfade_speed = 200\n"));

        // What the player changes in the older program counts here: a changed setting, and one nobody had touched.
        const std::string changed =
            older.save(mine, {{"music_volume", "20"}, {"skip_intro", "true"}, {"key_planets", "Y, none"}});
        std::string expected = replaced(mine, "\nmusic_volume = 35\n", "\nmusic_volume = 20\n");
        expected = replaced(expected, "\n#skip_intro = false\n", "\nskip_intro = true\n");
        expected = replaced(expected, "\n#key_planets = P, F3\n", "\nkey_planets = Y, none\n");
        CHECK(brought_up_to_date(changed) == expected);
        // A default set there is a choice from then on.
        CHECK(brought_up_to_date(older.save(mine, {{"music_volume", "100"}})) ==
              replaced(mine, "\nmusic_volume = 35\n", "\nmusic_volume = 100\n"));
    }
    // One setting that sets others: the older program writes those down, nobody has chosen them.
    PlayerConfig c;
    c.comfort.access.sight = ColourSight::red_green;
    const std::string sight = format_config(c);
    const std::string between = test::OlderProgram(old_file("2026-12-25.txt")).save(sight);
    CHECK(has(between, "\naccess_signs = true\n"));
    CHECK(brought_up_to_date(between) == sight);
}

TEST_CASE("settings file: a battle window switched off in an older program stays off beside the new file",
          "[core][config][older]") {
    // That version had the windows of the panel, today's file has its tiles (#1015).
    const test::OlderProgram older(old_file("2026-12-24.txt"));
    const std::string line = "\nbattle_specials = false\n";

    const std::string fresh = format_config({});
    const std::string own = "ship, weapons, crew, systems tab, specials, initiative";
    const std::string without = "ship, weapons, crew, systems tab, specials hidden, initiative";
    REQUIRE(has(fresh, "\n#battle_panel_own = " + own + "\n"));
    for (const std::string& before :
         {fresh, players_file(), replaced(fresh, "\n#battle_panel_own = " + own, "\nbattle_panel_own = " + own)}) {
        const std::string between = older.save(before, {{"battle_specials", "false"}});
        REQUIRE(has(between, line));
        const std::string now = brought_up_to_date(between);
        CHECK(has(now, "\nbattle_panel_own = " + without + "\n"));
        CHECK(has(now, line));  // for the older program
        CHECK(has(now, "\n#battle_panel_target = "));
        // The older program finds it off and changes nothing; shown again here, it stays shown here.
        CHECK(brought_up_to_date(older.save(now)) == now);
        PlayerConfig shown = parse_config(now).config;
        shown.comfort.comforts.battle_panel = {};
        const std::string again = update_config(now, shown);
        CHECK(has(again, "\n#battle_panel_own = " + own + "\n"));
        CHECK(brought_up_to_date(older.save(again)) == again);
        // Another window there: only this one goes, too.
        const std::string more = brought_up_to_date(older.save(again, {{"battle_target_crew", "false"}}));
        CHECK(has(more, "\n#battle_panel_own = " + own + "\n"));
        CHECK(has(more, "\nbattle_panel_target = crew hidden, weapons, systems, ship\n"));
    }
    // The first change here without a start in between writes the same.
    const std::string between = older.save(fresh, {{"battle_specials", "false"}});
    const PlayerConfig known = parse_config(between).config;
    PlayerConfig quiet = known;
    quiet.comfort.music_volume = 40;
    const WrittenConfig written = write_config(between, known, quiet);
    CHECK(written.problem.empty());
    CHECK(written.text == replaced(brought_up_to_date(between), "\n#music_volume = auto\n", "\nmusic_volume = 40\n"));
    // Everything off was the panel of the original.
    const std::string all = older.save(fresh, {{"battle_specials", "false"},
                                               {"battle_crew", "false"},
                                               {"battle_ships_to_move", "false"},
                                               {"battle_target_systems", "false"},
                                               {"battle_target_weapons", "false"},
                                               {"battle_target_crew", "false"},
                                               {"battle_numbers", "false"}});
    CHECK(has(brought_up_to_date(all), "\nbattle_tiles = false\n"));
    // `fullscreen = true` of a version before start_as counts, too.
    const std::string full = replaced(fresh, "\n#start_as = auto\n",
                                      "\n#start_as = auto\n\n# Start in full screen.\n# Values: true or false. "
                                      "Default: false. Example: fullscreen = true\nfullscreen = true\n");
    CHECK(parse_config(brought_up_to_date(full)).config.program.old_fullscreen);
}

TEST_CASE("settings file: a line written by hand counts, not the one an older program has added",
          "[core][config][older]") {
    const std::string fresh = format_config({});
    for (const char* name : {"2026-12-23.txt", "2026-12-24.txt", "2026-12-25.txt", "2026-12-26.txt"}) {
        INFO(name);
        const std::string between = test::OlderProgram(old_file(name)).save(fresh, {{"music_volume", "40"}});
        for (const char* mine : {"\nmusic_volume = 70\n", "\nmusic_volume = 100\n"}) {
            const std::string text = replaced(between, "\n#music_volume = auto\n", mine);
            CHECK(brought_up_to_date(text) == replaced(fresh, "\n#music_volume = auto\n", mine));
            CHECK(std::ranges::any_of(refresh_config(text).taken_out, [](const std::string& line) {
                return has(line, "'music_volume' is taken out");
            }));
        }
    }
}

TEST_CASE("settings file: a value behind a # does not count, stays, and is told", "[core][config]") {
    const std::string fresh = format_config({});
    const std::string text = replaced(fresh, "\n#music_volume = auto\n", "\n#music_volume = 40\n");
    const ConfigParse parsed = parse_config(text);
    CHECK(parsed.config == PlayerConfig{});
    REQUIRE(parsed.mistakes.size() == 1);
    CHECK(parsed.mistakes.front().switched_off);
    CHECK(parsed.mistakes.front().text == "#music_volume = 40");
    CHECK(parsed.warnings.size() == 1);
    // It stays, and taking the '#' away is enough.
    const std::string now = brought_up_to_date(text);
    CHECK(has(now, "Example: music_volume = 40\n"));
    CHECK(has(now, "\n#music_volume = auto\n"));
    CHECK(has(now, "\n#music_volume = 40\n"));
    CHECK(parse_config(now).mistakes.size() == 1);
    CHECK(parse_config(replaced(now, "\n#music_volume = 40\n", "\nmusic_volume = 40\n")).config.comfort.music_volume ==
          40);
    // A note with ';' is a note, whatever it says.
    CHECK(parse_config(replaced(fresh, "\n#music_volume = auto\n", "\n; music_volume = 40\n#music_volume = auto\n"))
              .mistakes.empty());
    // Beside a line that counts it was switched off on purpose, and a sentence is no setting.
    CHECK(parse_config(replaced(text, "\n#music_volume = 40\n", "\nmusic_volume = 60\n#music_volume = 40\n"))
              .mistakes.empty());
    const std::string words = replaced(fresh, "\n#vsync = true\n", "\n#vsync = true\n# vsync = false made it jump\n");
    CHECK(parse_config(words).mistakes.empty());
    CHECK(brought_up_to_date(words) == words);
}

TEST_CASE("settings file: a wrong value stays until the setting gets a right one", "[core][config]") {
    const std::string fresh = format_config({});
    const std::string wrong = replaced(fresh, "\n#music_volume = auto\n", "\nmusic_volume = loud\n");
    const std::string now = brought_up_to_date(wrong);
    CHECK(now == replaced(fresh, "\n#music_volume = auto\n", "\n#music_volume = auto\nmusic_volume = loud\n"));
    CHECK(parse_config(now).mistakes.size() == 1);
    PlayerConfig quiet;
    quiet.comfort.music_volume = 40;
    CHECK(update_config(now, {}, quiet, {}) == replaced(fresh, "\n#music_volume = auto\n", "\nmusic_volume = 40\n"));
    // In an older file, where the setting has another value than today's default without a right line.
    CHECK(has(brought_up_to_date("[graphics]\nwidescreen = yes\n"), "\nwidescreen = crisp\nwidescreen = yes\n"));
    // A list that is not understood stays when the lists are changed.
    PlayerConfig lists;
    lists.comfort.build_lists = {{.name = "One", .items = {1, 2}}};
    const std::string list = replaced(fresh, "\n#build_list =\n", "\n#build_list =\nbuild_list = no list\n");
    CHECK(brought_up_to_date(list) == list);
    CHECK(has(update_config(list, {}, lists, {}), "\nbuild_list = none | 1 2 | One\nbuild_list = no list\n"));
}

TEST_CASE("settings file: the default chosen in the game goes behind the #, typed by hand it stays", "[core][config]") {
    const std::string fresh = format_config({});
    const std::string pinned = replaced(fresh, "\n#music_volume = auto\n", "\nmusic_volume = 100\n");
    CHECK(brought_up_to_date(pinned) == pinned);
    // Another setting is changed, or this one there and back.
    PlayerConfig other;
    other.comfort.effects_volume = 50;
    const std::string more = update_config(pinned, {}, other, {});
    CHECK(more == replaced(pinned, "\n#effects_volume = auto\n", "\neffects_volume = 50\n"));
    PlayerConfig quiet;
    quiet.comfort.music_volume = 40;
    CHECK(update_config(update_config(pinned, {}, quiet, {}), quiet, {}, {}) == fresh);
    // "Default" on a page releases it, but no setting that has another value.
    const std::vector<std::string> released{"music_volume", "effects_volume"};
    CHECK(write_config(pinned, {}, {}, {}, released).text == fresh);
    CHECK(write_config(more, other, other, {}, released).text ==
          replaced(fresh, "\n#effects_volume = auto\n", "\neffects_volume = 50\n"));
}

TEST_CASE("settings file: the lines of a newer version survive this one", "[core][config]") {
    const std::string newer = replaced(format_config({}), "\n" + std::string{kEffectsText} + "\n",
                                       "\n## Something new.\n## Values: 1 to 9. Default: 5. Example: brand_new = 7\n"
                                       "#brand_new = 5\n\n## Something else.\n## Values: 1 to 9. Default: 5. Example: "
                                       "also_new = 7\nalso_new = 8\n\n" +
                                           std::string{kEffectsText} + "\n");
    const std::string now = brought_up_to_date(newer);
    CHECK_FALSE(has(now, "brand_new"));  // the newer version writes it again
    CHECK(has(now, "\nalso_new = 8\n"));
    CHECK(now == replaced(format_config({}), "\n#music_volume = auto\n", "\n#music_volume = auto\nalso_new = 8\n"));
}
