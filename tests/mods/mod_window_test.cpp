// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The window of a mod (#2804) without a program around it: script/window.lua in the file, the numbers that main.lua
// shows, their lines in a save, the answers out of plain facts, and the finished texts. The game behind the facts is
// tests/app/mod_windows_test.cpp.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../new_game_input.hpp"
#include "../work_time.hpp"
#include "mod_support.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/mods/window.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2;

namespace {

constexpr std::string_view kShown = R"("shown": ["debt", "left"])";
constexpr std::string_view kQuiet = "on('turn_end', function() end)";

// The longest text there can be, full of one place.
std::string places() {
    std::string out;
    while (out.size() + 3 <= 3999) {
        out += "{1}";
    }
    return out;
}

test::ModFiles with_window(const std::string& main, const std::string& window,
                           const std::string& more = std::string{kShown}) {
    test::ModFiles files = test::mod_files("test.window", "", more);
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text =
                R"({"title": "The Loan", "head": "Your debt", "sum": "{1} owes {2} BC, and {9} more.", "name": "Name",
"lines": "one\ntwo", "braces": "{x} {0} {12} {", "trick": "{1}{2}", "units": "{1} {money}, {research} {Money} {money", "places": ")" +
                places() + R"(", "plain4000": ")" + std::string(3999, 'a') + R"(", "braces4000": ")" +
                std::string(3999, '{') + R"(",  "long": ")" + std::string(1500, 'a') + R"("})";
        } else if (name == "text/de.json") {
            text = R"({"title": "Der Kredit", "head": "Deine Schulden"})";
        }
    }
    files.emplace_back("script/main.lua", main);
    if (!window.empty()) {
        files.emplace_back("script/window.lua", window);
    }
    return files;
}

std::shared_ptr<const mods::Mod> mod_of(const test::ModFiles& files) {
    const mods::ReadMod read = test::read_mod(files);
    INFO((read.problems.empty() ? std::string{} : read.problems.front().sentence(Language::english)));
    REQUIRE(read.mod);
    return read.mod;
}
std::string mistake(const test::ModFiles& files) {
    const mods::ReadMod read = test::read_mod(files);
    REQUIRE_FALSE(read.mod);
    REQUIRE_FALSE(read.problems.empty());
    return read.problems.front().sentence(Language::english);
}

// An empire with two colonies, two others that it knows, and a record of three turns with a gap.
mods::WindowFacts facts() {
    return {.turn = 9,
            .person = 0,
            .own_name = "Humans",
            .now = {.turn = 8,
                    .income = -4,
                    .production = 20,
                    .research = 7,
                    .food = 1,
                    .population = 30,
                    .command_used = 3,
                    .command_points = 5},
            .treasury = 250,
            .colonies = {{.name = "Sol III",
                          .population = 8,
                          .most_population = 12,
                          .production = 20,
                          .food = 1,
                          .research = 7,
                          .income = 3},
                         {.name = "{1}", .population = 2}},
            .empires = {{.name = "First", .relation = std::uint8_t{5}, .trade = 0, .research = 0, .spies = 2},
                        {.name = "Second"}},
            .turns = {{.turn = 5, .income = 10}, {.turn = 7, .income = 12}}};
}

mods::FilledWindow filled(const std::string& body, const mods::WindowFacts& of = facts(),
                          const std::vector<mods::ShownNumber>& shown = {}, std::string_view language = "en") {
    const auto mod = mod_of(with_window(std::string{kQuiet}, "on('page', function() " + body + " end)"));
    return mods::fill_window(*mod, shown, of, language);
}
// What one value looks like in a text.
std::string written(const std::string& value, const std::vector<mods::ShownNumber>& shown = {}) {
    const mods::FilledWindow out = filled("page.text('trick') page.number(" + value + ")", facts(), shown);
    INFO(value << ": " << out.detail);
    REQUIRE(out.fault == scripting::Fault::none);
    return out.parts.at(0).text;
}

const sim::TurnRules& rules() {
    static const sim::TurnRules made = [] {
        auto read = sim::TurnRules::from_rule_file(*test::shipped_rules().numbers);
        REQUIRE(read.has_value());
        return std::move(*read);
    }();
    return made;
}
sim::TurnState new_game() {
    const auto save = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
    REQUIRE(save.has_value());
    auto state = save::to_turn_state(*save, "new");
    REQUIRE(state.has_value());
    return std::move(*state);
}
mods::ReadScripts again(const mods::GameScripts& scripts, const std::vector<std::string>& lines) {
    return mods::read_scripts(mods::script_files(scripts), lines, *test::shipped_rules().numbers,
                              test::shipped_limits());
}

}  // namespace

// ---- the file ----

TEST_CASE("mod window: the file brings window.lua beside its script", "[mods][script][window]") {
    const auto mod = mod_of(with_window(std::string{kQuiet}, "local a = 1"));
    CHECK(mod->window == "local a = 1");
    CHECK(mod->shown == std::vector<std::string>{"debt", "left"});
    const auto other = mod_of(with_window(std::string{kQuiet}, "local a = 2"));
    CHECK(other->content != mod->content);
    // The yes of the player counts for this text, too.
    CHECK(mods::script_mark(*other) != mods::script_mark(*mod));
    const auto without = mod_of(with_window(std::string{kQuiet}, "", ""));
    CHECK(without->window.empty());
}

TEST_CASE("mod window: what is wrong in the file is said with its place", "[mods][script][window][security]") {
    test::ModFiles alone = with_window(std::string{kQuiet}, "local a = 1", "");
    std::erase_if(alone, [](const auto& f) { return f.first == "script/main.lua"; });
    CHECK_THAT(mistake(alone), ContainsSubstring("script/main.lua"));
    CHECK_THAT(mistake(with_window(std::string{kQuiet}, "")), ContainsSubstring("there is no script/window.lua"));
    CHECK_THAT(mistake(with_window(std::string{kQuiet}, "local a\n\x1b = 1")), ContainsSubstring("script/window.lua"));
    CHECK_THAT(mistake(with_window(std::string{kQuiet}, std::string(70'000, ' '))),
               ContainsSubstring("script/window.lua"));
    test::ModFiles empty = with_window(std::string{kQuiet}, "x");
    empty.back().second.clear();
    CHECK_THAT(mistake(empty), ContainsSubstring("the script is empty"));
    for (const auto& [shown, words] :
         std::vector<std::pair<std::string, std::string>>{{R"("shown": ["debt", "debt"])", "stands twice"},
                                                          {R"("shown": ["Debt"])", "small letters"},
                                                          {R"("shown": [1])", "small letters"},
                                                          {R"("shown": "debt")", "shown"}}) {
        CHECK_THAT(mistake(with_window(std::string{kQuiet}, "local a = 1", shown)), ContainsSubstring(words));
    }
    std::string many;
    for (std::size_t i = 0; i <= mods::kMostShown; ++i) {
        many += std::format("{}\"n{}\"", i == 0 ? "" : ", ", i);
    }
    CHECK_THAT(mistake(with_window(std::string{kQuiet}, "local a = 1", "\"shown\": [" + many + "]")),
               ContainsSubstring("shown"));
    CHECK_THAT(mistake([] {
                   test::ModFiles f = with_window(std::string{kQuiet}, "local a = 1");
                   f.emplace_back("script/other.lua", "local a = 1");
                   return f;
               }()),
               ContainsSubstring("script/other.lua"));
}

// ---- act.show ----

TEST_CASE("mod window: main.lua shows a number to a person, and the save keeps it", "[mods][script][window][saves]") {
    const auto mod = mod_of(with_window(
        "on('turn_end', function(e) act.show(1, 'debt', e.turn * -10) if e.turn == 1 then act.show(1, 'left', 5) end "
        "if act.show(2, 'left', 1) or act.show(1, 'nothing', 1) then error('taken') end end)",
        "local a = 1"));
    mods::GameScripts scripts = mods::scripts_of(std::vector{mod});
    sim::TurnState game = new_game();
    const sim::TurnState before = game;
    for (int n = 0; n < 2; ++n) {
        ++game.stardate;
        const mods::ScriptsStep step = mods::run_scripts(scripts, game, rules(), GameMode::remake);
        // A note to a person is no change of the game: nothing in the journal, nothing for the recording.
        CHECK(step.journal.empty());
        CHECK_FALSE(step.game_changed);
        CHECK(step.news.empty());
    }
    REQUIRE(scripts[0].runs());
    CHECK(std::ranges::equal(game.players.bytes(), before.players.bytes()));
    CHECK(game.rng.seed() == before.rng.seed());
    const std::vector<mods::ShownNumber> expected{{.empire = 0, .name = 0, .number = -20},
                                                  {.empire = 0, .name = 1, .number = 5}};
    CHECK(scripts[0].shown == expected);
    const std::vector<std::string> lines = mods::script_lines(scripts);
    CHECK(std::ranges::count(lines, "shown 1 debt -20") == 1);
    const mods::ReadScripts read = again(scripts, lines);
    REQUIRE(read.scripts.size() == 1);
    CHECK(read.scripts[0].runs());
    CHECK(read.scripts[0].shown == expected);
    CHECK(mods::script_lines(read.scripts) == lines);
}

TEST_CASE("mod window: made-up numbers of a save end the script and nothing else",
          "[mods][script][window][saves][security]") {
    const auto mod = mod_of(with_window(std::string{kQuiet}, "local a = 1"));
    const mods::GameScripts scripts = mods::scripts_of(std::vector{mod});
    const std::vector<std::string> plain = mods::script_lines(scripts);
    const auto ends = [&](const std::vector<std::string>& more) {
        std::vector<std::string> lines = plain;
        lines.insert(lines.end(), more.begin(), more.end());
        const mods::ReadScripts read = again(scripts, lines);
        REQUIRE(read.scripts.size() == 1);
        CHECK(read.scripts[0].shown.empty() == !read.scripts[0].runs());
        return read.scripts[0].end == mods::ScriptEnd::other_program;
    };
    CHECK_FALSE(ends({"shown 1 debt 1000000000", "shown 13 left -1000000000"}));
    for (const char* line : {"shown 0 debt 1", "shown 14 debt 1", "shown 256 debt 1", "shown -1 debt 1",
                             "shown 1 other 1", "shown 1 debt", "shown 1 debt 1000000001", "shown 1 debt 1 1",
                             "shown 1 debt x", "shown", "shown x debt 1", "shown 1 debt 99999999999999999999"}) {
        INFO(line);
        CHECK(ends({line}));
    }
    CHECK(ends({"shown 1 debt 1", "shown 1 debt 1"}));
}

// ---- the answers ----

TEST_CASE("mod window: it is told its own numbers, and nothing for what is not known", "[mods][script][window]") {
    CHECK(written("game.turn()") == "9-");  // the second place has no value: a dash
    CHECK(written("game.own('treasury')") == "250-");
    CHECK(written("game.own('income')") == "-4-");
    CHECK(written("game.own('colonies')") == "2-");
    CHECK(written("game.own('command_points')") == "5-");
    // What the record notes behind turn 5 is how turn 6 begins.
    CHECK(written("game.own_at('income', 6)") == "10-");
    CHECK(written("game.own_at('income', 8)") == "12-");
    CHECK(written("game.own_at('income', 9)") == "-4-");
    for (const char* unknown :
         {"game.own_at('income', 7)", "game.own_at('income', 1)", "game.own_at('income', 10)",
          "game.own_at('income', 1000000000)", "game.colony(3, 'food')", "game.dealings(2, 'trade')",
          "game.dealings(3, 'spies')", "game.shown('debt')", "nil"}) {
        INFO(unknown);
        CHECK(written(unknown) == "--");
    }
    CHECK(written("game.colony(1, 'most_population')") == "12-");
    CHECK(written("game.colony(2, 'production')") == "0-");  // of his own colony a 0 is a 0
    CHECK(written("game.dealings(1, 'trade')") == "0-");
    CHECK(written("game.dealings(1, 'spies')") == "2-");
    CHECK(written("game.met_empires()") == "2-");
    CHECK(written("game.relation(1) == 'war' and 1 or 2") == "1-");
    CHECK(written("game.relation(2) == nil and 1 or 2") == "1-");
    CHECK(written("game.relation(3) == nil and 1 or 2") == "1-");
}

TEST_CASE("mod window: it gets the numbers of its own person alone", "[mods][script][window][security]") {
    const std::vector<mods::ShownNumber> shown{{.empire = 0, .name = 1, .number = 7},
                                               {.empire = 1, .name = 0, .number = 666}};
    CHECK(written("game.shown('left')", shown) == "7-");
    CHECK(written("game.shown('debt')", shown) == "--");
    const mods::FilledWindow misspelt = filled("game.shown('dept')", facts(), shown);
    CHECK(misspelt.fault == scripting::Fault::error);
    CHECK(misspelt.parts.empty());
}

// ---- the words ----

TEST_CASE("mod window: texts are filled once, by the mod's own words and the program's names",
          "[mods][script][window][security]") {
    const mods::FilledWindow out = filled(
        "page.heading('head') page.text('sum') page.empire_name(1) page.number(-20) "
        "page.text('trick') page.colony_name(2) page.number(5) page.text('lines') page.text('braces') page.number(1) "
        "page.text('trick') page.empire_name(0) page.word('sum')");
    INFO(out.detail);
    REQUIRE(out.parts.size() == 6);
    CHECK(out.parts[0].text == "Your debt");
    CHECK(out.parts[1].text == "First owes -20 BC, and - more.");
    CHECK(out.parts[2].text == "{1}5");  // a name that looks like a place is a name
    CHECK(out.parts[3].text == "one two");
    CHECK(out.parts[4].text == "{x} {0} {12} {");
    CHECK(out.parts[5].text == "Humans{1} owes {2} BC, and {9} more.");
    CHECK(filled("page.heading('head')", facts(), {}, "de").parts.at(0).text == "Deine Schulden");
    CHECK(filled("page.heading('name')", facts(), {}, "de").parts.at(0).text == "Name");  // its default language
    for (const char* wrong : {"page.heading('nothing')", "page.text('head') page.colony_name(3)",
                              "page.text('head') page.empire_name(3)", "page.text('head') page.word('nothing')"}) {
        INFO(wrong);
        CHECK(filled(wrong).fault == scripting::Fault::error);
    }
}

TEST_CASE("mod window: money and research have the words of the player's data", "[mods][script][window]") {
    mods::WindowFacts german = facts();
    german.units = {.money = "MC", .research = "FP"};
    german.own_name = "{money}";
    const std::string body =
        "page.text('units') page.number(5) page.text('units') page.empire_name(0) "
        "page.table() page.column('units') page.row() page.word('units')";
    const mods::FilledWindow out = filled(body, german);
    INFO(out.detail);
    REQUIRE(out.parts.size() == 3);
    CHECK(out.parts[0].text == "5 MC, FP {Money} {money");
    CHECK(out.parts[1].text == "{money} MC, FP {Money} {money");  // a name is never filled
    CHECK(out.parts[2].columns.at(0) == "{1} MC, FP {Money} {money");
    CHECK(out.parts[2].rows.at(0).at(0).text == "{1} MC, FP {Money} {money");
    CHECK(filled(body).parts[0].text == "5 BC, RP {Money} {money");
}

TEST_CASE("mod window: a table has a cell for every column, and a bar its number", "[mods][script][window]") {
    const mods::FilledWindow out = filled(
        "page.table() page.column('name') page.column('head') page.row() page.colony_name(1) "
        "page.row() page.word('name') page.number(nil) page.bar('head', nil, 10) page.bar('head', -3, 10)");
    REQUIRE(out.parts.size() == 3);
    using Cell = mods::WindowPart::Cell;
    CHECK(out.parts[0].columns == std::vector<std::string>{"Name", "Your debt"});
    CHECK(out.parts[0].rows ==
          std::vector<std::vector<Cell>>{{{"Sol III", false}, {"", false}}, {{"Name", false}, {"-", true}}});
    CHECK_FALSE(out.parts[1].value.has_value());
    CHECK(out.parts[2].value == -3);
    CHECK(out.parts[2].most == 10);
}

TEST_CASE("mod window: its letters have an end", "[mods][script][window][security]") {
    const mods::FilledWindow out = filled("for i = 1, 200 do page.text('long') end");
    REQUIRE(out.fault == scripting::Fault::none);
    std::size_t all = 0;
    for (const mods::WindowPart& part : out.parts) {
        CHECK(part.text.size() <= mods::kLongestWindowText);
        all += part.text.size();
    }
    CHECK(all <= mods::kMostWindowLetters);
    CHECK(all > mods::kMostWindowLetters / 2);
}

// ---- the trial of the tool ----

TEST_CASE("mod window: the trial of the tool fills it with little and with much", "[mods][script][window]") {
    const auto tried = [](const std::string& window, const std::string& main = std::string{kQuiet}) {
        return mods::try_script(*mod_of(with_window(main, window)));
    };
    const mods::ScriptReport good = tried(
        "on('page', function() page.table() page.column('name') page.column('head') "
        "for i = 1, game.own('colonies') do page.row() page.colony_name(i) page.number(game.colony(i, 'food')) end "
        "for i = 1, game.met_empires() do page.text('sum') page.empire_name(i) page.number(game.shown('debt')) end "
        "end)");
    INFO((good.problems.empty() ? std::string{} : good.problems.front().sentence(Language::english)));
    CHECK(good.problems.empty());
    CHECK(good.window_instructions > 0);
    // A mistake that only a player with empires he knows would meet.
    const mods::ScriptReport late =
        tried("on('page', function()\nif game.met_empires() > 0 then page.text('nothing') end end)");
    REQUIRE(late.problems.size() == 1);
    CHECK(late.problems[0].file == "script/window.lua");
    CHECK(late.problems[0].line == 2);
    CHECK_FALSE(late.problems[0].warning);
    const mods::ScriptReport silent = tried("local a = 1");
    REQUIRE(silent.problems.size() == 1);
    CHECK(silent.problems[0].warning);
    const mods::ScriptReport misspelt =
        tried("on('page', function() end)", "on('turn_end', function() act.show(1, 'dept', 1) end)");
    REQUIRE(misspelt.problems.size() == 1);
    CHECK_THAT(misspelt.problems[0].sentence(Language::english), ContainsSubstring("dept"));
}

TEST_CASE("mod window: the trial of the tool notes a text that is too long for its place (#3023)",
          "[mods][script][window]") {
    const auto a = [](std::size_t n) { return std::string(n, 'a'); };
    test::ModFiles files = with_window(
        "on('turn_start', function() act.tell(1, 'msg') end) "
        "on('turn_end', function() act.ask(1, 'ask', { 'yes', closed = 'yes' }) end) "
        "on('answered', function() end)",
        "on('page', function() page.text('page') page.text('fits') page.table() page.column('cell') page.row() "
        "page.word('ok') end)");
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = std::format(R"({{"title": "T", "page": "{}", "fits": "{}", "cell": "{}", "msg": "{}", "ask": "{}",
"yes": "{}", "ok": "ok"}})",
                               a(1001), a(1000), a(61), a(601), a(301), a(61));
        } else if (name == "text/de.json") {
            text = std::format(R"({{"title": "T", "ok": "{}"}})", a(61));
        }
    }
    const mods::ScriptReport report = mods::try_script(*mod_of(files));
    std::vector<std::string> told;
    for (const package::Problem& p : report.problems) {
        CHECK(p.warning);
        CHECK_THAT(p.text.en, ContainsSubstring("cuts it in its middle"));
        told.push_back(p.file + " " + p.text.en.substr(0, p.text.en.find(" has ")));
    }
    std::ranges::sort(told);
    CHECK(told == std::vector<std::string>{"text/de.json the text \"ok\"", "text/en.json the text \"ask\"",
                                           "text/en.json the text \"cell\"", "text/en.json the text \"msg\"",
                                           "text/en.json the text \"page\"", "text/en.json the text \"yes\""});
}

// What the limit of instructions does not see: the program's own work on the texts. Measured against the same page with
// a text without places, so a slow machine and a build with memory checks change both.
TEST_CASE("mod window: a text full of places costs no more than its letters", "[mods][script][window][security]") {
    const auto page_of = [](const std::string& text) {
        return mod_of(with_window(std::string{kQuiet}, "on('page', function() for i = 1, 200 do page.text('" + text +
                                                           "') for n = 1, 9 do page.word('braces4000') end end end)"));
    };
    const auto places = page_of("places"), plain = page_of("plain4000");
    mods::FilledWindow with, without;
    double more = 1e9, less = 1e9;
    for (int n = 0; n < 3; ++n) {
        less = std::min(less, test::worked_seconds_of([&] { without = mods::fill_window(*plain, {}, facts(), "en"); }));
        more = std::min(more, test::worked_seconds_of([&] { with = mods::fill_window(*places, {}, facts(), "en"); }));
    }
    INFO(more << " s with places, " << less << " s without, " << with.detail);
    REQUIRE(with.fault == scripting::Fault::none);
    REQUIRE(without.fault == scripting::Fault::none);
    CHECK(with.parts.size() == without.parts.size());  // as long as each other, when they are cut
    CHECK(more < 10 * less + 0.05);                    // each value worked out at every place: some hundred times
}

TEST_CASE("mod window: a number beyond the limit of an answer is the limit and no fault",
          "[mods][script][window][saves][security]") {
    mods::WindowFacts rich = facts();
    rich.treasury = 2'000'000'000;
    rich.now.income = -2'000'000'000;
    rich.colonies.front().production = 5'000'000'000;
    const mods::FilledWindow out = filled(
        "page.text('trick') page.number(game.own('treasury')) page.number(game.own('income')) "
        "page.text('trick') page.number(game.colony(1, 'production')) page.number(game.own_at('income', 9))",
        rich);
    INFO(out.detail);
    REQUIRE(out.fault == scripting::Fault::none);
    CHECK(out.parts.at(0).text == "1000000000-1000000000");
    CHECK(out.parts.at(1).text == "1000000000-1000000000");
}

// A game that was begun before act.show was there goes on with the list of functions of then (mod_script_test.cpp); one
// with a number this program does not know goes on without its script and says so.
TEST_CASE("mod window: a game with unknown rules of scripts goes on without the script",
          "[mods][script][window][saves]") {
    CHECK(mods::kScriptRules == 4);
    const mods::GameScripts scripts =
        mods::scripts_of(std::vector{mod_of(with_window(std::string{kQuiet}, "local a = 1"))});
    const std::vector<std::string> lines = mods::script_lines(scripts);
    const std::string now = std::format(" {} runs", mods::kScriptRules);
    const std::size_t at = lines.front().find(now);
    REQUIRE(at != std::string::npos);
    for (const int rules : {mods::kOldestRules - 1, mods::kScriptRules + 1, -1}) {
        INFO(rules);
        std::vector<std::string> other = lines;
        other.front().replace(at, now.size(), std::format(" {} runs", rules));
        const mods::ReadScripts read = again(scripts, other);
        REQUIRE(read.scripts.size() == 1);
        CHECK(read.lost == 0);
        CHECK(read.scripts[0].end == mods::ScriptEnd::other_program);
        CHECK(read.scripts[0].ended_now);  // the player is told
    }
}

// ---- panels (#2846) ----

TEST_CASE("mod panel: the file names the screens it stands beside", "[mods][script][window][panel]") {
    const std::string window = "on('panel', function() end)";
    const auto with = [&window](const std::string& list) {
        return with_window(std::string{kQuiet}, window, R"("panels": )" + list);
    };
    CHECK(mod_of(with("[]"))->panels == std::array<bool, 4>{});
    CHECK(mod_of(with(R"(["fleets", "map"])"))->panels == std::array<bool, 4>{true, false, false, true});
    CHECK_THAT(mistake(with(R"(["map", "map"])")), ContainsSubstring("stands twice"));
    CHECK_THAT(mistake(with(R"(["battle"])")), ContainsSubstring("\"battle\""));
    CHECK_THAT(mistake(with("[7]")), ContainsSubstring("must be \"map\""));
    CHECK_FALSE(mistake(with(R"("map")")).empty());
    CHECK_FALSE(mistake(with(R"(["map", "colony", "colonies", "fleets", "map"])")).empty());
    CHECK_THAT(mistake(with_window(std::string{kQuiet}, "", R"("panels": ["map"])")),
               ContainsSubstring("script/window.lua"));
}

TEST_CASE("mod panel: it hears beside which screen it stands, and has a share of work of its own",
          "[mods][script][window][panel]") {
    const auto mod = mod_of(
        with_window(std::string{kQuiet},
                    "on('page', function(e) page.text('head') assert(e.screen == nil and e.colony == nil) end)\n"
                    "on('panel', function(e) page.text('trick') page.number(e.turn) page.number(e.colony or -1)\n"
                    "assert(e.screen == 'colony' and API_VERSION >= 2) end)"));
    mods::WindowFacts on_screen = facts();
    const auto text = [&](std::string_view panel) {
        const mods::FilledWindow out = mods::fill_window(*mod, {}, on_screen, "en", panel);
        INFO(out.detail);
        REQUIRE(out.fault == scripting::Fault::none);
        CHECK(out.listens);
        return out.parts.at(0).text;
    };
    CHECK(text({}) == "Your debt");
    CHECK(text("colony") == "9-1");  // not one of his
    on_screen.colony_on_screen = 2;
    CHECK(text("colony") == "92");
    // A page may work more than a panel.
    const auto busy = mod_of(with_window(std::string{kQuiet},
                                         "local function work() for i = 1, 100000 do local a = i * 2 end end\n"
                                         "on('page', work) on('panel', work)"));
    CHECK(mods::fill_window(*busy, {}, on_screen, "en").fault == scripting::Fault::none);
    const mods::FilledWindow over = mods::fill_window(*busy, {}, on_screen, "en", "map");
    CHECK(over.fault == scripting::Fault::instructions);
    CHECK(over.parts.empty());
}

TEST_CASE("mod panel: the trial of the tool looks at each of them", "[mods][script][window][panel]") {
    const auto tried = [](const std::string& window, const std::string& more) {
        return mods::try_script(*mod_of(with_window(std::string{kQuiet}, window, more))).problems;
    };
    const std::string on_map = R"("panels": ["map"])", two = R"("panels": ["map", "colony"])";
    CHECK(tried("on('panel', function() page.text('head') end)", on_map).empty());
    CHECK(tried("on('panel', function() page.text('head') end) on('page', function() page.text('head') end)", two)
              .empty());
    const auto colony = tried("on('panel', function(e) if e.screen == 'colony' then\nerror('no') end end)", two);
    REQUIRE(colony.size() == 1);
    CHECK(colony[0].line == 2);
    CHECK_FALSE(colony[0].warning);
    CHECK_THAT(colony[0].sentence(Language::english), ContainsSubstring("panel \"colony\""));
    // A colony of another empire is on the screen, too: then there is no number of his.
    const std::string on_colony = R"("panels": ["colony"])";  // alone: beside the map there is never one
    const auto foreign = tried("on('panel', function(e) page.text('sum') page.colony_name(e.colony) end)", on_colony);
    REQUIRE(foreign.size() == 1);
    CHECK_FALSE(foreign[0].warning);
    CHECK_THAT(foreign[0].sentence(Language::english), ContainsSubstring("the colony of another empire"));
    CHECK(tried("on('panel', function(e) if e.colony then page.text('sum') page.colony_name(e.colony) end end)",
                R"("panels": ["colony"])")
              .empty());
    const auto deaf = tried("on('page', function() page.text('head') end)", on_map);
    REQUIRE(deaf.size() == 1);
    CHECK(deaf[0].warning);
    CHECK_THAT(deaf[0].sentence(Language::english), ContainsSubstring("no function for the moment \"panel\""));
    const auto unnamed = tried("on('panel', function() page.text('head') end)", R"("shown": ["debt"])");
    REQUIRE(unnamed.size() == 1);
    CHECK(unnamed[0].warning);
    CHECK_THAT(unnamed[0].sentence(Language::english), ContainsSubstring("names no \"panels\""));
}
