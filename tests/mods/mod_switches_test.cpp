// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The switches of the rules in a mod (#2942): what the reader takes and refuses, which mod decides, and the layer over
// the player's own choice. No game data.
#include "openmoo2/sim/mod_switches.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "mod_support.hpp"
#include "openmoo2/mods/order.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"

using namespace openmoo2;
using Ids = std::vector<std::string>;

namespace {

constexpr std::string_view kHoles = "opt.galaxy.no_wormholes";
constexpr std::string_view k169 = "opt.galaxy.shape_16_9", k219 = "opt.galaxy.shape_21_9";

// A mod with this text as its one file of rules.
test::ModFiles with_rules(const std::string& id, const std::string& text) {
    test::ModFiles files = test::mod_files(id, {});
    files.back().second = text;
    return files;
}
test::ModFiles with_switches(const std::string& id, const std::string& list) {
    return with_rules(id, std::format("{{\"switches\": {{{}}}}}", list));
}
// The one mistake in both languages, "" = none.
std::string mistake(const mods::ReadMod& read, Language language = Language::english) {
    const auto found = std::ranges::find(read.problems, false, &package::Problem::warning);
    CHECK((read.mod == nullptr) == (found != read.problems.end()));
    return found == read.problems.end() ? std::string{} : found->sentence(language);
}
bool has(const std::string& text, std::string_view part) {
    INFO(text);
    return text.find(part) != std::string::npos;
}
std::shared_ptr<const mods::Mod> mod(const std::string& id, const std::string& list) {
    const auto read = test::read_mod(with_switches(id, list));
    INFO(mistake(read));
    REQUIRE(read.mod);
    return read.mod;
}
sim::ModLine line(std::string_view id, bool on, const std::string& by = "test.a") {
    return {.id = std::string{id}, .on = on, .mod = by, .name = by};
}

}  // namespace

TEST_CASE("mod switches: a file may have them beside numbers or alone (#2942)", "[mods][rules]") {
    const auto alone = mod("test.a", R"("opt.galaxy.no_wormholes": true, "fix.ui.score_icons": false)");
    REQUIRE(alone->switches.size() == 2);
    CHECK(alone->switches[0].id == "fix.ui.score_icons");  // in a fixed order
    CHECK_FALSE(alone->switches[0].on);
    CHECK(alone->switches[1].id == kHoles);
    CHECK(alone->switches[1].on);
    CHECK(alone->switches[1].file == "rules/numbers.json");
    CHECK(alone->numbers.empty());
    const auto both = test::read_mod(
        with_rules("test.b", R"({"set": {"council.interval": 20}, "switches": {"opt.galaxy.no_wormholes": true}})"));
    REQUIRE(both.mod);
    CHECK(both.mod->numbers.size() == 1);
    CHECK(both.mod->switches.size() == 1);
    // What is switched is a part of the content that a save and a network game compare.
    CHECK(mod("test.a", R"("opt.galaxy.no_wormholes": true)")->content !=
          mod("test.a", R"("opt.galaxy.no_wormholes": false)")->content);
    // A file with neither says nothing.
    CHECK(has(mistake(test::read_mod(with_rules("test.c", "{}"))), "\"set\""));
}

TEST_CASE("mod switches: what is refused names file and line (#2942)", "[mods][rules]") {
    struct Case {
        std::string list;
        std::string en, de;
    };
    const std::vector<Case> cases{
        {"\n\"opt.galaxy.no_such\": true", "line 2: there is no switch \"opt.galaxy.no_such\"",
         "einen Schalter \"opt.galaxy.no_such\" gibt es nicht"},
        {"\n\n\"fix.events.arrival_without_zoom\": true", "line 3: the switch",
         "steht für ein neues Spiel nicht zur Wahl"},
        {"\n\"opt.galaxy.wide\": true", "is not offered for a new game", "nicht zur Wahl"},
        {"\n\"opt.galaxy.no_wormholes\": 1", "must be true or false, not 1", "muss true oder false sein, nicht 1"},
        {"\n\"opt.galaxy.no_wormholes\": null", "must be true or false", "muss true oder false sein"},
        {"\n\"opt.galaxy.shape_16_9\": true,\n\"opt.galaxy.shape_21_9\": true",
         "line 3: \"opt.galaxy.shape_21_9\" and \"opt.galaxy.shape_16_9\" (rules/numbers.json, line 2) exclude each "
         "other",
         "schließen einander aus"},
        {"\n\"opt.newgame.race_picks_15\": true,\n\"opt.newgame.race_picks_20\": true", "exclude each other",
         "schließen einander aus"},
    };
    for (const Case& c : cases) {
        INFO(c.list);
        const auto read = test::read_mod(with_switches("test.bad", c.list));
        CHECK(has(mistake(read), c.en));
        CHECK(has(mistake(read), "rules/numbers.json"));
        CHECK(has(mistake(read, Language::german), c.de));
    }
    // Two steps of one setting, one of them off, go together.
    CHECK(mod("test.good", R"("opt.galaxy.shape_16_9": false, "opt.galaxy.shape_21_9": true)")->switches.size() == 2);
    // The same one in two files, and two that exclude each other there.
    for (const auto& [list, says] :
         {std::pair{"\"opt.galaxy.shape_16_9\": true", "stands in rules/numbers.json too, in line 1"},
          std::pair{"\"opt.galaxy.shape_21_9\": true", "exclude each other"}}) {
        test::ModFiles files = with_switches("test.two", R"("opt.galaxy.shape_16_9": true)");
        files.emplace_back("rules/other.json", std::format("{{\"switches\": {{{}}}}}", list));
        CHECK(has(mistake(test::read_mod(files)), says));
    }
    CHECK_FALSE(
        mistake(test::read_mod(with_rules("test.list", R"({"switches": ["opt.galaxy.no_wormholes"]})"))).empty());
}

TEST_CASE("mod switches: a damaged file changes nothing (#2942)", "[mods][rules]") {
    const std::string whole = R"({"switches": {"opt.galaxy.no_wormholes": true, "opt.galaxy.shape_21_9": true}})";
    for (std::size_t n = 0; n < whole.size(); ++n) {  // cut off at every place
        INFO(whole.substr(0, n));
        CHECK(test::read_mod(with_rules("test.cut", whole.substr(0, n))).mod == nullptr);
    }
    CHECK(test::read_mod(with_rules("test.cut", whole)).mod != nullptr);
}

TEST_CASE("mod switches: every switch the Rules window offers can be set, and no other (#2942)", "[mods][rules]") {
    std::size_t taken = 0;
    for (const sim::RuleOptionDef& def : sim::rule_option_registry()) {
        INFO(def.id);
        const bool offered = sim::selectable_in(def, sim::RuleMode::remake) && !sim::earlier_shape(def.id);
        const auto read = test::read_mod(with_switches("test.each", std::format("\"{}\": true", def.id)));
        CHECK((read.mod != nullptr) == offered);
        taken += read.mod ? 1U : 0U;
    }
    CHECK(taken > 200);
}

TEST_CASE("mod switches: of two mods the later one decides, a setting as a whole (#2942)", "[mods][rules]") {
    const std::vector<std::shared_ptr<const mods::Mod>> wish{
        mod("test.a", R"("opt.galaxy.no_wormholes": true, "opt.galaxy.shape_16_9": true, "fix.ui.score_icons": true)"),
        mod("test.b",
            R"("opt.galaxy.no_wormholes": false, "opt.galaxy.shape_21_9": true, "fix.ui.score_icons": true)")};
    const auto ab = mods::switches_of(wish, {0, 1}, "de");
    REQUIRE(ab.lines.size() == 3);
    CHECK(ab.lines[0] == sim::ModLine{"fix.ui.score_icons", true, "test.b", "Titel von test.b"});
    CHECK(ab.lines[1] == sim::ModLine{std::string{kHoles}, false, "test.b", "Titel von test.b"});
    CHECK(ab.lines[2] == sim::ModLine{std::string{k219}, true, "test.b", "Titel von test.b"});
    REQUIRE(ab.contests.size() == 2);  // the one they agree about is none
    for (const mods::Contest& c : ab.contests) {
        CHECK(c.loser == 0);
        CHECK(c.winner == 1);
    }
    const auto ba = mods::switches_of(wish, {1, 0}, "en");
    REQUIRE(ba.lines.size() == 3);
    CHECK(ba.lines[1].on);
    CHECK(ba.lines[2].id == k169);
    CHECK(ba.lines[2].name == "Title of test.a");
    // Whatever two mods say, what comes out is a list that a game can begin with.
    for (const auto& lines : {ab.lines, ba.lines}) {
        CHECK(sim::validate_rule_options(sim::rule_option_registry(), sim::RuleMode::remake,
                                         sim::ModSwitches{lines}.begin({std::string{k169}})));
    }
}

TEST_CASE("mod switches: they lie over the player's own choice and leave it alone (#2942)", "[sim][rules][mods]") {
    const Ids own{"fix.ui.score_icons", std::string{k169}};
    sim::ModSwitches mods({line(kHoles, true), line(k219, true), line("fix.ui.score_icons", false)});
    const Ids on = mods.begin(own);
    CHECK(on == Ids{std::string{kHoles}, std::string{k219}});
    CHECK(mods.own(on) == own);
    CHECK(mods.against(on).empty());
    // A switch no mod speaks of is his; on a line of a mod his click is kept apart.
    Ids now{"opt.galaxy.more_planets", std::string{k169}};
    CHECK(mods.own(now) == Ids{"fix.ui.score_icons", "opt.galaxy.more_planets", std::string{k169}});
    const Ids against = mods.against(now);
    CHECK(against == Ids{"test.a:-opt.galaxy.no_wormholes", "test.a:opt.galaxy.shape_16_9"});
    CHECK(mods.with_against(on, against) == Ids{std::string{k169}});
    // The original's way is a choice, too.
    sim::ModSwitches off({line(k219, false)});
    CHECK(off.begin(own) == Ids{"fix.ui.score_icons"});
    CHECK(off.against({std::string{k219}}) == Ids{"test.a:opt.galaxy.shape_21_9"});
    // Without a mod nothing is another one.
    sim::ModSwitches none;
    CHECK(none.begin(own) == own);
    CHECK(none.own(on) == on);
}

TEST_CASE("mod switches: what was decided against a mod counts for that mod only (#2942)", "[sim][rules][mods]") {
    sim::ModSwitches a({line(kHoles, true, "test.a")}), b({line(kHoles, true, "test.b")});
    const Ids against{"test.a:-opt.galaxy.no_wormholes"};
    CHECK(a.with_against(a.begin({}), against).empty());
    CHECK(b.with_against(b.begin({}), against) == Ids{std::string{kHoles}});
    // It waits for its mod, and goes when the player takes the mod's way again.
    CHECK(b.against(b.begin({}), against) == against);
    CHECK(a.against(a.begin({}), against).empty());
    // Entries by hand or from another version do nothing.
    for (const char* bad : {"", ":", "test.a", "test.a:", "test.a:-", "test.a:opt.galaxy.wide", "test.a:opt.no.such",
                            "test.a:-opt.galaxy.no_orion", "opt.galaxy.no_wormholes"}) {
        INFO(bad);
        CHECK(a.with_against(a.begin({}), {bad}) == Ids{std::string{kHoles}});
    }
    // The list does not grow without end: the newest stay.
    Ids many;
    for (int n = 0; n < 500; ++n) {
        many.push_back(std::format("test.m{}:-{}", n, kHoles));
    }
    const Ids kept = a.against({}, many);
    REQUIRE(kept.size() == sim::kMostAgainst);
    CHECK(kept.back() == against.front());
}
