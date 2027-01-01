// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The own names a mod brings for things of the game (#2490): what the reader takes, every mistake once, and whose name
// counts. Made-up names, no game data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "mod_support.hpp"
#include "openmoo2/mods/mod.hpp"
#include "openmoo2/mods/order.hpp"

using namespace openmoo2;
using test::mod_files;

namespace {

// A mod with these names and nothing else.
mods::ReadMod of_names(const std::string& en, const std::string& de = "{}", bool whole = false) {
    auto files = mod_files("test.names", "");
    files.emplace_back("names/en.json", en);
    files.emplace_back("names/de.json", de);
    return test::read_mod(files, whole);
}
// The first mistake; "" = the mod can be used.
std::string mistake(const mods::ReadMod& read, Language language = Language::english) {
    const auto found = std::ranges::find(read.problems, false, &package::Problem::warning);
    CHECK((read.mod == nullptr) == (found != read.problems.end()));
    return found == read.problems.end() ? std::string{} : found->sentence(language);
}
bool says(const std::string& text, std::string_view part) {
    INFO(text);
    return text.find(part) != std::string::npos;
}

}  // namespace

TEST_CASE("mod names: a mod names things of the game in each language (#2490)", "[mods][names]") {
    const auto read =
        of_names(R"({"computer:2": "Thinker", "hull:2": "Barge"})", R"({"computer:2": "Denker ß", "hull:2": "Kahn"})");
    REQUIRE(read.mod);
    CHECK(read.mod->names.at("en").at("computer:2") == "Thinker");
    CHECK(read.mod->names.at("de").at("computer:2") == "Denker ß");
    CHECK(read.mod->named_things() == std::vector<std::string>{"computer:2", "hull:2"});
    // They are only shown, so the number that a save keeps stays the same.
    CHECK(read.mod->content == of_names("{}").mod->content);
    CHECK(of_names("{}").mod->named_things().empty());
    // A language that mod.json does not name is told and not used.
    auto files = mod_files("test.names", "");
    files.emplace_back("names/fr.json", R"({"hull:2": "Barge"})");
    const auto french = test::read_mod(files);
    REQUIRE(french.mod);
    CHECK(french.mod->names.empty());
    CHECK(french.problems.size() == 1);
}

TEST_CASE("mod names: as long as the longest one of its kind, counted as the player sees it", "[mods][names]") {
    CHECK(of_names(R"({"hull:2": "123456789012345"})").mod);
    CHECK(of_names(R"({"hull:2": "ÄÖÜäöüß89012345"})").mod);
    CHECK(says(mistake(of_names(R"({"hull:2": "1234567890123456"})")), "must be a text of 1 to 15 characters"));
    CHECK(of_names(R"({"hull:2": "123456789012…"})").mod);
    CHECK(of_names(R"({"race:5": "12345678901"})").mod);
    CHECK(says(mistake(of_names(R"({"race:5": "123456789012"})")), "must be a text of 1 to 11 characters"));
    CHECK(says(mistake(of_names(R"({"hull:2": "1234567890123…"})")), "has 16 letters on the screen, at most 15"));
}

TEST_CASE("mod names: what the game cannot show is a mistake with file and line", "[mods][names]") {
    const auto wrong = [](const std::string& line, std::string_view told) {
        const auto read = of_names("{\n" + line + "\n}");
        INFO(line);
        CHECK_FALSE(read.mod);
        CHECK(says(mistake(read), "names/en.json, line 2"));
        CHECK(says(mistake(read), told));
    };
    wrong(R"("house:7": "X")", "\"house:7\" must be a kind and a number like building:7; the kinds are technology");
    wrong(R"("building": "X")", "must be a kind and a number");
    wrong(R"("building:49": "X")", "there is no \"building:49\", only building:1 to building:48");
    wrong(R"("building:07": "X")", "only building:1 to building:48");
    wrong(R"("building:7": 7)", "must be a text of 1 to 32 characters");
    wrong(R"("building:7": "")", "must be a text of 1 to 32 characters");
    wrong(R"("building:7": " ")", "must not begin or end with a blank");
    wrong(R"("building:7": "Yard ")", "must not begin or end with a blank");
    // Two blanks at which no line ends: the game draws them like any other.
    for (const std::string blank : {"\\u00a0", "\\u202f"}) {
        wrong(R"("building:7": ")" + blank + "\"", "must not begin or end with a blank");
        wrong(R"("building:7": ")" + blank + "Yard\"", "must not begin or end with a blank");
        wrong(R"("building:7": "Yard)" + blank + "\"", "must not begin or end with a blank");
    }
    CHECK(of_names(R"({"building:7": "Yard\u00a0Two"})").mod);
    // Signs the fonts lack, and those that German data show as umlauts.
    wrong(R"("building:7": "Верфь")", "do not have in every language: В е р ф ь");
    wrong(R"("building:7": "Café")", "do not have in every language: é");
    wrong(R"("building:7": "Yard $1 [x]")", "do not have in every language: $ [ ]");
    wrong(R"("building:7": "Yard %s")", "must not have the sign %");  // a text of the game would fill it
    for (const std::string sign : {"@", "^", "~"}) {                  // the fonts draw other signs there (#2874)
        const std::string names = "{\n\"building:7\": \"Yard " + sign + "x\"\n}";
        const auto checked = of_names(names, "{}", true);
        CHECK_FALSE(checked.mod);
        CHECK(says(mistake(checked), "names/en.json, line 2"));
        CHECK(says(mistake(checked), "the sign " + sign + ", which the game draws as another one"));
        // Who has such a mod goes on playing with it.
        const auto played = of_names(names);
        REQUIRE(played.mod);
        CHECK(played.mod->names.at("en").at("building:7") == "Yard -x");
        CHECK(std::ranges::count_if(played.problems, [](const package::Problem& p) {
                  return p.warning && says(p.sentence(Language::english), "draws as another one");
              }) == 1);
    }
    CHECK(of_names(R"({"building:7": "Yard_2 `a` & <b> + c"})").mod);
    // Signs nobody sees: a line, the code of a colour, one that turns the text.
    wrong(R"("building:7": "Yard\nQuit")", "cannot be seen (U+000A)");
    wrong(R"("building:7": "Yard\u0081")", "cannot be seen (U+0081)");
    wrong(R"("building:7": "a\u202Eb")", "cannot be seen (U+202E)");
    wrong(R"("building:7": "A", "building:7": "B")", "for the second time");
    CHECK(says(mistake(of_names("[]")), "one object"));
    // One wrong name, and nothing of the mod is used; the sentence is there in German, too.
    const auto half = of_names(R"({"building:7": "Yard"})", R"({"building:70": "Werft"})");
    CHECK_FALSE(half.mod);
    CHECK(says(mistake(half, Language::german), "names/de.json, Zeile 1: \"building:70\" gibt es nicht"));
}

TEST_CASE("mod names: a renamed part whose technology keeps its name is told", "[mods][names]") {
    const auto notes = [](const std::string& en) {
        const auto read = of_names(en);
        REQUIRE(read.mod);
        std::string all;
        for (const package::Problem& p : read.problems) {
            CHECK(p.warning);
            all += p.sentence(Language::english) + "\n";
        }
        return all;
    };
    const RuleTable& weapons = *test::shipped_rules().numbers->find("design.weapon");
    const RuleTable& buildings = *test::shipped_rules().numbers->find("ai.building_tech");
    const std::string tech = "technology:" + std::to_string(weapons.at(3, 0));
    CHECK(says(notes(R"({"weapon:3": "Ray"})"), tech + " (weapon:3)"));
    CHECK(says(notes("{\"" + tech + "\": \"Ray\"}"), "weapon:3 (" + tech + ")"));
    CHECK(notes("{\"" + tech + "\": \"Ray\", \"weapon:3\": \"Ray\"}").empty());
    CHECK(
        says(notes(R"({"building:7": "Yard"})"), "technology:" + std::to_string(buildings.at(0, 7)) + " (building:7)"));
    // The word for several without the one for one; the other way round several take the name of one.
    CHECK(says(notes(R"({"weapons:3": "Rays"})"), "weapon:3 (weapons:3)"));
    CHECK(notes(R"({"hull:1": "Barge"})").empty());
    // Many of them are one note.
    CHECK(says(notes(R"({"weapon:3": "A", "weapon:4": "B", "weapon:5": "C", "weapon:6": "D", "weapon:7": "E"})"),
               " (+2)"));
    CHECK(notes(R"({"race:5": "Our Folk"})").empty());  // nothing belongs to a race
    CHECK(of_names(R"({"race:5": "Our Folk"})").mod->named_things() == std::vector<std::string>{"race:5"});
}

TEST_CASE("mod names: a second language only says what is different (#2490)", "[mods][names]") {
    const RuleTable& weapons = *test::shipped_rules().numbers->find("design.weapon");
    const std::string tech = "technology:" + std::to_string(weapons.at(3, 0));
    const std::string both = "{\"" + tech + "\": \"Ray\", \"weapon:3\": \"Ray\"}";
    // The technology has its name from the default language, so nothing keeps that of the game.
    CHECK(of_names(both, R"({"weapon:3": "Strahl"})").problems.empty());
    // What the default language has said is not said again, and what only the second one changes stands with its file.
    const auto once = of_names(R"({"weapon:3": "Ray"})", R"({"weapon:3": "Strahl"})");
    REQUIRE(once.problems.size() == 1);
    CHECK(once.problems[0].file == "names/en.json");
    const auto second = of_names("{}", R"({"weapon:3": "Strahl"})");
    REQUIRE(second.problems.size() == 1);
    CHECK(second.problems[0].file == "names/de.json");
}

TEST_CASE("mod names: the later mod names a thing, in the language of the data or its own", "[mods][names]") {
    const auto mod = [](const std::string& id, const std::string& en, const std::string& de) {
        auto files = mod_files(id, "");
        files.emplace_back("names/en.json", en);
        files.emplace_back("names/de.json", de);
        return test::read_mod(files).mod;
    };
    const std::vector<std::shared_ptr<const mods::Mod>> all{
        mod("test.one", R"({"building:7": "One", "building:8": "Eight"})", R"({"building:7": "Eins"})"),
        mod("test.two", R"({"building:7": "Two"})", "{}")};
    const auto names = [&all](const std::vector<std::size_t>& order, std::string_view language) {
        return mods::own_names(all, order, language);
    };
    CHECK(names({0}, "en") == mods::NameList{{"building:7", "One"}, {"building:8", "Eight"}});
    CHECK(names({0}, "de") == mods::NameList{{"building:7", "Eins"}, {"building:8", "Eight"}});
    CHECK(names({0}, "fr") == names({0}, "en"));
    CHECK(names({0, 1}, "de").at("building:7") == "Two");  // it says it in its default language
    CHECK(names({1, 0}, "de").at("building:7") == "Eins");
    CHECK(names({}, "en").empty());
}

TEST_CASE("mod names: the word for several comes from the same list as the name of one (#2490)", "[mods][names]") {
    const auto mod = [](const std::string& id, const std::string& en, const std::string& de) {
        auto files = mod_files(id, "");
        files.emplace_back("names/en.json", en);
        files.emplace_back("names/de.json", de);
        return test::read_mod(files).mod;
    };
    const std::vector<std::shared_ptr<const mods::Mod>> all{
        mod("test.one", R"({"weapon:3": "Ray", "weapons:3": "Rays", "hull:1": "Barge", "hulls:1": "Barges"})",
            R"({"weapon:3": "Strahl"})"),
        mod("test.two", R"({"weapon:3": "Beam"})", "{}")};
    // A lower mod that names only one weapon: several of them are not called as the upper one has it.
    const mods::NameList both = mods::own_names(all, {0, 1}, "en");
    CHECK(both.at("weapon:3") == "Beam");
    CHECK_FALSE(both.contains("weapons:3"));
    CHECK(both.at("hulls:1") == "Barges");
    // The same in one mod, whose German list has no word for several.
    const mods::NameList german = mods::own_names(all, {0}, "de");
    CHECK(german.at("weapon:3") == "Strahl");
    CHECK_FALSE(german.contains("weapons:3"));
    CHECK(mods::own_names(all, {0}, "en").at("weapons:3") == "Rays");
    CHECK(mods::own_names(all, {1, 0}, "en").at("weapons:3") == "Rays");
}
