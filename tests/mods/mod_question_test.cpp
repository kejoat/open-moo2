// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question of a mod's script to one person (#2845) without a program around it: act.ask with its table of answers,
// the moment `answered`, what happens when nobody answers, the line of a save, and the trial of the tool. A new game
// from made-up names, the real rules.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../new_game_input.hpp"
#include "mod_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/scripting/lua_engine.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2;

namespace {

constexpr int kControl = 0x28, kEliminated = 0x24;
constexpr std::uint8_t kPerson = 100;

std::shared_ptr<const mods::Mod> mod_of(const std::string& script, const std::string& id = "test.asks") {
    test::ModFiles files = test::mod_files(
        id, "",
        R"("variables": [{"id": "count", "type": "counter", "min": -1000, "max": 1000000}], "shown": ["heard"])");
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text =
                R"({"title": "Loan", "ask": "A loan?", "ask.more": "More?", "yes": "Yes", "no": "No", "later": "Later",
"never": "Never", "fifth": "Fifth"})";
        }
    }
    files.emplace_back("script/main.lua", script);
    files.emplace_back("script/window.lua", "on('page', function() end)");
    const mods::ReadMod read = test::read_mod(files);
    INFO((read.problems.empty() ? std::string{} : read.problems.front().sentence(Language::english)));
    REQUIRE(read.mod);
    return read.mod;
}

const sim::TurnRules& rules() {
    static const sim::TurnRules made = [] {
        auto read = sim::TurnRules::from_rule_file(*test::shipped_rules().numbers);
        REQUIRE(read.has_value());
        return std::move(*read);
    }();
    return made;
}
const sim::TurnState& new_game() {
    static const sim::TurnState made = [] {
        const auto save = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
        REQUIRE(save.has_value());
        auto state = save::to_turn_state(*save, "new");
        REQUIRE(state.has_value());
        return std::move(*state);
    }();
    return made;
}

mods::ReadScripts read_lines(const mods::GameScripts& scripts, const std::vector<std::string>& lines) {
    return mods::read_scripts(mods::script_files(scripts), lines, *test::shipped_rules().numbers,
                              test::shipped_limits());
}

// A game with these scripts; a turn is ended without the rules of the turn itself.
struct Played {
    explicit Played(const std::vector<std::string>& texts) {
        std::vector<std::shared_ptr<const mods::Mod>> mods;
        for (std::size_t i = 0; i < texts.size(); ++i) {
            mods.push_back(mod_of(texts[i], std::format("test.asks{}", i)));
        }
        scripts = mods::scripts_of(mods);
    }
    explicit Played(const std::string& text) : Played(std::vector{text}) {}

    mods::ScriptsStep turn(bool begins = false) {
        game.stardate += begins ? 0 : 1;
        mods::ScriptsStep step = mods::run_scripts(scripts, game, rules(), GameMode::remake, begins);
        CHECK(step.machine_fault.empty());
        return step;
    }
    void answer(std::uint8_t n, std::size_t script = 0) {
        REQUIRE(scripts.at(script).open_question() != nullptr);
        scripts[script].asked->given = n;
    }
    void save_and_load() {
        const mods::ReadScripts read = read_lines(scripts, mods::script_lines(scripts));
        CHECK(read.lost == 0);
        REQUIRE(read.scripts.size() == scripts.size());
        CHECK(mods::script_lines(read.scripts) == mods::script_lines(scripts));
        for (std::size_t i = 0; i < scripts.size(); ++i) {
            CHECK(read.scripts[i].end == scripts[i].end);
            CHECK(read.scripts[i].asked == scripts[i].asked);
        }
        scripts = read.scripts;
    }
    [[nodiscard]] std::int64_t count(std::size_t script = 0) const { return scripts.at(script).values.at(0); }

    mods::GameScripts scripts{};
    sim::TurnState game = new_game();
};

// Asks in turn 2 and counts what it hears: 1000 for each answer, and 1 to 3 for which one.
constexpr std::string_view kAsks = R"(
on("turn_start", function(event)
  if event.turn == 2 then
    assert(act.ask(1, "ask", { "yes", "no", "later", closed = "no" }))
  end
end)
local worth = { yes = 1, no = 2, later = 3 }
on("answered", function(event)
  assert(event.turn == 2 and event.who == 1 and event.question == "ask")
  act.add("count", 1000 + worth[event.answer])
end)
)";

// One call of act.ask in the room: "" = it was taken, else the error of the script.
std::string called(const std::string& call) {
    const auto mod = mod_of("on('turn_start', function() local taken, why = " + call +
                            " assert(taken, why) act.add('count', 1) end)");
    mods::GameScripts scripts = mods::scripts_of(std::vector{mod});
    sim::TurnState game = new_game();
    (void)mods::run_scripts(scripts, game, rules(), GameMode::remake, true);
    if (!scripts[0].state.stop) {
        CHECK(scripts[0].open_question() != nullptr);
        return {};
    }
    CHECK_FALSE(scripts[0].asked);
    std::string last = "stopped";
    for (const std::string& line : log::recent_lines()) {
        last = line.find("the game goes on without it") != std::string::npos ? line : last;
    }
    return last;
}

}  // namespace

// ---- asking ----

TEST_CASE("mod question: the answer of the person comes once, at the end of the turn", "[mods][script][ask]") {
    for (std::uint8_t given = 0; given < 3; ++given) {
        INFO("answer " << int{given});
        for (const bool saved : {false, true}) {
            Played p(std::string{kAsks});
            (void)p.turn(true);
            CHECK_FALSE(p.scripts[0].asked);
            const mods::ScriptsStep step = p.turn();
            CHECK(step.asked == std::vector{0});
            CHECK(step.news.empty());
            CHECK_FALSE(step.game_changed);  // a question is no change of the game
            CHECK(step.journal.empty());
            REQUIRE(p.scripts[0].open_question() != nullptr);
            CHECK(*p.scripts[0].open_question() ==
                  mods::AskedQuestion{
                      .empire = 0, .turn = 2, .text = "ask", .answers = {"yes", "no", "later"}, .closed = 1});
            if (saved) {
                p.save_and_load();  // while it waits
            }
            p.answer(given);
            CHECK(p.scripts[0].open_question() == nullptr);
            if (saved) {
                p.save_and_load();  // and when it has its answer
            }
            CHECK(p.count() == 0);
            (void)p.turn();
            CHECK(p.count() == 1001 + given);
            CHECK_FALSE(p.scripts[0].asked);
            (void)p.turn();
            CHECK(p.count() == 1001 + given);
        }
    }
}

// Nobody waits for anybody: whatever has become of the person, the script hears the answer that its author named.
TEST_CASE("mod question: without an answer the one for a closed box counts", "[mods][script][ask]") {
    const auto play = [](const auto& happens) {
        Played p(std::string{kAsks});
        (void)p.turn(true);
        (void)p.turn();
        REQUIRE(p.scripts[0].open_question() != nullptr);
        happens(p);
        (void)p.turn();
        CHECK(p.scripts[0].runs());
        CHECK_FALSE(p.scripts[0].asked);
        return p.count();
    };
    CHECK(play([](Played&) {}) == 1002);                                           // the turn has run out
    CHECK(play([](Played& p) { p.game.players.w8(0, kEliminated, 1); }) == 1002);  // he is beaten
    CHECK(play([](Played& p) { p.game.players.w8(0, kControl, 1); }) == 1002);     // a computer goes on for him
    CHECK(play([](Played& p) { p.save_and_load(); }) == 1002);
    // An answer that was given before counts, whatever happens then.
    CHECK(play([](Played& p) {
              p.answer(0);
              p.game.players.w8(0, kEliminated, 1);
          }) == 1001);
}

TEST_CASE("mod question: a script that does not listen to the answer is asked no second time", "[mods][script][ask]") {
    Played p(
        std::string{"on('turn_start', function(e) if e.turn == 1 then act.ask(1, 'ask', { 'yes', closed = 'yes' }) "
                    "end act.add('count', 1) end)"});
    (void)p.turn(true);
    REQUIRE(p.scripts[0].open_question() != nullptr);
    (void)p.turn();
    CHECK_FALSE(p.scripts[0].asked);
    CHECK(p.count() == 2);
}

// `answered` comes before everything else of the turn, and a new question may follow at once: one box a turn.
TEST_CASE("mod question: an answer can lead to the next question, one in a turn", "[mods][script][ask]") {
    Played p(std::string{R"(
on("turn_start", function(event)
  if event.turn == 1 then act.ask(1, "ask", { "yes", "no", closed = "no" }) end
  act.add("count", 1)
end)
on("turn_end", function(event)
  local taken, why = act.ask(1, "ask", { "yes", closed = "yes" })
  assert(event.turn ~= 1 or not taken and why == "the game refuses it now")
  act.add("count", 10)
end)
on("answered", function(event)
  assert(game.counter("count") % 10 == 1 and game.turn() == event.turn)
  if event.question == "ask" and event.turn == 1 then
    assert(act.ask(event.who, "ask.more", { "later", "never", closed = "never" }))
    local taken, why = act.ask(1, "ask", { "yes", closed = "yes" })
    assert(not taken and why == "too many questions in this turn")
  end
  act.add("count", 100)
end)
)"});
    (void)p.turn(true);
    p.answer(0);
    (void)p.turn();
    REQUIRE(p.scripts[0].runs());
    CHECK(p.count() == 112);
    REQUIRE(p.scripts[0].open_question() != nullptr);
    CHECK(p.scripts[0].asked->text == "ask.more");
    CHECK(p.scripts[0].asked->turn == 2);
}

TEST_CASE("mod question: who is no person is not asked, and the log says why", "[mods][script][ask]") {
    Played p(
        std::string{"on('turn_start', function() local taken, why = act.ask(2, 'ask', { 'yes', closed = 'yes' }) "
                    "assert(taken == false and why == 'the game refuses it now') act.add('count', 1) end)"});
    (void)p.turn(true);
    CHECK(p.scripts[0].runs());
    CHECK(p.count() == 1);
    CHECK_FALSE(p.scripts[0].asked);
    const std::vector<std::string> log = log::recent_lines();
    CHECK(std::ranges::any_of(
        log, [](const std::string& l) { return l.find("no person plays empire 2") != std::string::npos; }));
    // The same empire with a person is asked.
    p.game.players.w8(1, kControl, kPerson);
    p.scripts[0].values[0] = 0;
    (void)p.turn();
    CHECK(p.scripts[0].end == mods::ScriptEnd::fault);  // its own assert: this time it was taken
}

// Each box is one to click away: messages and questions of all mods together have one limit for each person.
TEST_CASE("mod question: questions count among the boxes of a turn", "[mods][script][ask][security]") {
    const std::string tells =
        "on('turn_start', function() act.tell(1, 'ask') end) "
        "on('turn_end', function() act.tell(1, 'ask') end)";
    const std::string asks =
        "on('turn_start', function() if act.ask(1, 'ask', { 'yes', closed = 'yes' }) then act.add('count', 1) end end)";
    Played p({asks, asks, asks, asks, tells, tells, tells, tells});
    const mods::ScriptsStep step = p.turn();
    CHECK(step.asked.size() + step.news.size() == static_cast<std::size_t>(mods::kMostMessages));
    CHECK(step.news.size() == 4);  // at the end of the turn, before the questions
    CHECK(step.asked.size() == 4);
    Played late({tells, tells, tells, tells, tells, asks, asks, asks, asks});
    const mods::ScriptsStep other = late.turn();
    CHECK(other.news.size() == 8);
    CHECK(other.asked.empty());
    CHECK(late.count(5) == 0);
}

// ---- the table of answers ----

TEST_CASE("mod question: a table of answers is checked place by place", "[mods][script][ask][security]") {
    CHECK(called("act.ask(1, 'ask', { 'yes', closed = 'yes' })") == "");
    CHECK(called("act.ask(1, 'ask', { 'yes', 'no', 'later', 'never', closed = 'never' })") == "");
    CHECK(called("act.ask(1, 'ask', { [1] = 'yes', [2] = 'no', closed = 'no' })") == "");
    const auto wrong = [](const std::string& answers, const std::string& why) {
        INFO(answers);
        CHECK_THAT(called("act.ask(1, 'ask', " + answers + ")"), ContainsSubstring(why));
    };
    wrong("{ 'yes', 'no' }", "closed = \"...\" is missing");
    wrong("{ 'yes', 'no', close = 'no' }", "closed = \"...\" is missing");
    wrong("{ 'yes', 'no', closed = 'later' }", "a table of 1 to 4 keys of texts");
    wrong("{ closed = 'yes' }", "a table of 1 to 4 keys of texts");
    wrong("{}", "closed = \"...\" is missing");
    wrong("{ 'yes', 'yes', closed = 'yes' }", "a table of 1 to 4 keys of texts");
    wrong("{ 'yes', 'no', 'later', 'never', 'fifth', closed = 'no' }", "a table of 1 to 4 keys of texts");
    wrong("{ 'yes', nil, 'no', closed = 'no' }", "there is an answer 3 but none before it");
    wrong("{ 'yes', 2, closed = 'yes' }", "an answer is a number");
    wrong("{ 'yes', { 'no' }, closed = 'yes' }", "an answer is a table");
    wrong("{ 'yes', closed = 1 }", "an answer is a number");
    wrong("{ 'yes', closed = true }", "an answer is a boolean");
    wrong("{ 'Yes', closed = 'Yes' }", "a table of 1 to 4 keys of texts");
    wrong("{ string.rep('a', 300), closed = 'yes' }", "an answer is a text that is too long");
    wrong("'yes'", "'answers' must be a table of 1 to 4 keys of texts");
    wrong("nil", "'answers' must be a table of 1 to 4 keys of texts");
    wrong("{ 'yes', 'unknown', closed = 'yes' }", "the game refuses it now");
    CHECK_THAT(called("act.ask(1, 'unknown', { 'yes', closed = 'yes' })"),
               ContainsSubstring("the game refuses it now"));
    CHECK_THAT(called("act.ask(99, 'ask', { 'yes', closed = 'yes' })"), ContainsSubstring("the game refuses it now"));
    CHECK_THAT(called("act.ask(1, 'ask')"), ContainsSubstring("3 arguments expected, got 2"));
    CHECK_THAT(called("act.ask({ 'yes', closed = 'yes' }, 'ask', 1)"), ContainsSubstring("argument 1 is a table"));
    CHECK_THAT(called("act.tell(1, { 'yes', closed = 'yes' })"), ContainsSubstring("argument 2 is a table"));
}

// Reading the table runs nothing of the script and looks only at the places that count: no trick of a metatable answers
// for a place that is empty, and a table with a million other entries costs as much as a small one.
TEST_CASE("mod question: no function of the script runs while its table is read", "[mods][script][ask][security]") {
    CHECK_THAT(
        called("act.ask(1, 'ask', setmetatable({}, { __index = function() act.add('count', 5) return 'yes' end }))"),
        ContainsSubstring("is missing"));
    const auto cost = [](const std::string& more) {
        const auto engine = scripting::make_lua_engine();
        const auto mod = mod_of("local t = { 'yes', closed = 'yes' } local n = 0 " + more +
                                " on('turn_start', function() act.ask(1, 'ask', t) end)");
        mods::GameScripts scripts = mods::scripts_of(std::vector{mod});
        const std::uint64_t made = engine->load(mod->script, scripting::kModLimits).instructions;
        sim::TurnState game = new_game();
        (void)mods::run_scripts(scripts, game, rules(), GameMode::remake, true);
        REQUIRE(scripts[0].runs());
        CHECK(scripts[0].open_question() != nullptr);
        return scripts[0].state.instructions - scripting::kEventCost - made;
    };
    const std::uint64_t small = cost(""), large = cost("for i = 2, 3000 do t['k' .. i] = i end");
    CHECK(large < small + 100);
}

// ---- versions, faults, Classic ----

TEST_CASE("mod question: a game begun with an older program has neither act.ask nor its moment",
          "[mods][script][ask][saves]") {
    for (const int version : {1, 2}) {
        INFO("version " << version);
        const scripting::Limits then{.owner = scripting::Owner::mod, .version = version};
        const auto engine = scripting::make_lua_engine();
        CHECK(engine->load("assert(act.ask == nil)", then).fault == scripting::Fault::none);
        CHECK(engine->load("on('answered', function() end)", then).fault == scripting::Fault::error);
        CHECK_FALSE(scripting::has_event(scripting::Owner::mod, scripting::Event::answered, version));
        // Nor does a save of then hold a question.
        Played p(std::string{kAsks});
        std::vector<std::string> lines{
            std::format("script {} {} runs 1 0 0 0", mods::script_mark(*p.scripts[0].mod), version)};
        CHECK(read_lines(p.scripts, lines).scripts.at(0).runs());  // without the question it is right
        lines.emplace_back("question 1 2 1 0 ask yes no");
        const mods::ReadScripts read = read_lines(p.scripts, lines);
        REQUIRE(read.scripts.size() == 1);
        CHECK(read.scripts[0].end == mods::ScriptEnd::other_program);
    }
    CHECK_FALSE(scripting::has_event(scripting::Owner::campaign, scripting::Event::answered));
    CHECK_FALSE(scripting::has_event(scripting::Owner::window, scripting::Event::answered));
}

// The question goes with its script: who would hear the answer?
TEST_CASE("mod question: the question of a script that ends is over", "[mods][script][ask]") {
    Played p(
        std::string{"on('turn_end', function() act.ask(1, 'ask', { 'yes', closed = 'yes' }) end) "
                    "on('turn_start', function(e) if e.turn > 1 then error('x') end end)"});
    (void)p.turn(true);
    (void)p.turn();
    CHECK(p.scripts[0].end == mods::ScriptEnd::fault);
    CHECK_FALSE(p.scripts[0].asked);
    CHECK(std::ranges::none_of(mods::script_lines(p.scripts),
                               [](const std::string& l) { return l.starts_with("question"); }));
    // Ended by the player while it waits.
    Played q(std::string{kAsks});
    (void)q.turn(true);
    (void)q.turn();
    REQUIRE(q.scripts[0].open_question() != nullptr);
    q.scripts[0].end = mods::ScriptEnd::declined;
    CHECK(q.scripts[0].open_question() == nullptr);
    const std::vector<std::string> lines = mods::script_lines(q.scripts);
    CHECK(std::ranges::none_of(lines, [](const std::string& l) { return l.starts_with("question"); }));
    CHECK(read_lines(q.scripts, lines).scripts[0].end == mods::ScriptEnd::declined);
    (void)q.turn();
    CHECK(q.count() == 0);
    // A fault in the answer itself is one of the script, with its moment.
    Played r(
        std::string{"on('turn_start', function(e) if e.turn == 1 then act.ask(1, 'ask', { 'yes', closed = 'yes' }) "
                    "end end) on('answered', function() error('x') end)"});
    (void)r.turn(true);
    const mods::ScriptsStep step = r.turn();
    REQUIRE(step.news.size() == 1);
    CHECK(step.news[0].stopped);
    REQUIRE(r.scripts[0].state.stop);
    CHECK(r.scripts[0].state.stop->event == scripting::Event::answered);
    CHECK(read_lines(r.scripts, mods::script_lines(r.scripts)).scripts[0].state.stop == r.scripts[0].state.stop);
}

TEST_CASE("mod question: Classic asks nobody", "[mods][script][ask][classic]") {
    Played p(std::string{kAsks});
    (void)p.turn(true);
    (void)p.turn();
    const auto before = p.scripts[0].asked;
    REQUIRE(before);
    const mods::ScriptsStep step = mods::run_scripts(p.scripts, p.game, rules(), GameMode::classic);
    CHECK(step.asked.empty());
    CHECK(p.scripts[0].asked == before);
    CHECK(p.count() == 0);
}

// ---- the save ----

TEST_CASE("mod question: whatever a save says of a question, it is read, and the script ends when it is not right",
          "[mods][script][ask][saves][security]") {
    Played p(std::string{kAsks});
    (void)p.turn(true);
    (void)p.turn();
    const std::vector<std::string> good = mods::script_lines(p.scripts);
    REQUIRE(good.size() == 3);
    REQUIRE(good[1].starts_with("dice "));
    CHECK(good[2] == "question 1 2 2 0 ask yes no later");
    const auto stands = [&](const std::vector<std::string>& lines) {
        const mods::ReadScripts read = read_lines(p.scripts, lines);
        REQUIRE(read.scripts.size() == 1);
        CHECK(read.scripts[0].end == (read.scripts[0].asked ? mods::ScriptEnd::none : mods::ScriptEnd::other_program));
        return read.scripts[0].asked.has_value();
    };
    CHECK(stands(good));
    for (const std::string line : {"question 1 2 2 3 ask yes no later",
                                   "question 13 1000000000 4 4 ask yes no later never", "question 1 2 1 0 ask yes"}) {
        INFO(line);
        CHECK(stands({good[0], good[1], line}));
    }
    for (const std::string line :
         {"question", "question 1 2 2 0 ask", "question 0 2 2 0 ask yes no", "question 14 2 2 0 ask yes no",
          "question 1 0 2 0 ask yes no", "question 1 1000000001 2 0 ask yes no", "question 1 2 0 0 ask yes no",
          "question 1 2 3 0 ask yes no", "question 1 2 2 3 ask yes no", "question 1 2 2 -1 ask yes no",
          "question 1 2 2 0 none yes no", "question 1 2 2 0 ask yes none", "question 1 2 2 0 ask yes yes",
          "question 1 2 2 0 ask yes no later never fifth", "question x 2 2 0 ask yes no",
          "question 1 2 2 0 ask yes no later never fifth yes no later", "question  1 2 2 0 ask yes no"}) {
        INFO(line);
        CHECK_FALSE(stands({good[0], good[1], line}));
    }
    CHECK_FALSE(stands({good[0], good[1], good[2], good[2]}));  // one script has one question
}

// ---- the trial of the tool ----

TEST_CASE("mod question: the trial of the tool tries every answer", "[mods][script][ask]") {
    const auto tried = [](const std::string& script) { return mods::try_script(*mod_of(script)); };
    const std::string asks =
        "on('turn_start', function() act.ask(1, 'ask', { 'yes', 'no', closed = 'no' }) end) "
        "on('answered', function(event) ";
    const mods::ScriptReport good = tried(asks + "if event.answer == 'yes' then act.give_money(event.who, 5) end end)");
    CHECK(good.problems.empty());
    CHECK(good.events == std::vector<std::string>{"turn_start", "answered"});
    // A fault behind one answer alone is found, also in a question about an answer.
    const mods::ScriptReport one = tried(asks + "if event.answer == 'yes' then error('bad') end end)");
    REQUIRE(one.problems.size() == 1);
    CHECK_THAT(one.problems[0].text.en, ContainsSubstring("bad"));
    const mods::ScriptReport deep =
        tried(asks +
              "if event.answer == 'later' then error('deep') end "
              "if event.answer == 'yes' then act.ask(1, 'ask.more', { 'later', closed = 'later' }) end end)");
    REQUIRE(deep.problems.size() == 1);
    CHECK_THAT(deep.problems[0].text.en, ContainsSubstring("deep"));
    // A mod that answers every answer with a new question, out of 200 texts: some ten thousand there are. The trial
    // ends soon, because every room it makes is work.
    test::ModFiles files =
        test::mod_files("test.many", "", R"("variables": [{"id": "count", "type": "counter", "max": 9}])");
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = R"({"title": "Many")";
            for (int n = 0; n < 200; ++n) {
                text += std::format(R"(, "t{}": "T")", n);
            }
            text += "}";
        }
    }
    files.emplace_back("script/main.lua", R"(
local function ask(i, j)
  local b, keys = (i * 7 + j * 3) % 200, {}
  for n = 0, 3 do keys[n + 1] = "t" .. (b + 50 * n) % 200 end
  keys.closed = keys[1]
  act.ask(1, "t" .. (i * 31 + j * 17 + 1) % 200, keys)
end
on("turn_start", function() ask(1, 2) end)
on("answered", function(event)
  ask(math.tointeger(tonumber(event.question:sub(2))), math.tointeger(tonumber(event.answer:sub(2))))
end))");
    const mods::ReadMod many = test::read_mod(files);
    REQUIRE(many.mod);
    const mods::ScriptReport long_one = mods::try_script(*many.mod);
    CHECK(long_one.cut_short);
    CHECK(long_one.runs > 400);
    CHECK(long_one.runs < 6000);
    // Names the mod does not have, and a question whose answer nobody hears.
    const mods::ScriptReport unknown = tried(
        "on('turn_start', function() act.ask(1, 'ask', { 'yes', 'maybe', closed = 'yes' }) end) "
        "on('answered', function() end)");
    REQUIRE(unknown.problems.size() == 1);
    CHECK_THAT(unknown.problems[0].text.en, ContainsSubstring("there is no text maybe"));
    const mods::ScriptReport deaf =
        tried("on('turn_start', function() act.ask(1, 'ask', { 'yes', closed = 'yes' }) end)");
    REQUIRE(deaf.problems.size() == 1);
    CHECK(deaf.problems[0].warning);
    CHECK_THAT(deaf.problems[0].text.en, ContainsSubstring("no function for the moment \"answered\""));
}
