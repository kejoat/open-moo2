// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scripts of mods (#2801) without a program around them: the file, what they may ask and order, several at once,
// their limits, faults, the lines of a save, and the trial of the tool. A new game from made-up names, the real rules.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "mod_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2;

namespace {

constexpr int kTreasury = 0x32;
constexpr std::string_view kVariables =
    R"("variables": [{"id": "debt", "type": "counter", "max": 50, "each_empire": true}, {"id": "seen", "type": "flag"},
{"id": "count", "type": "counter", "min": -5, "max": 1000, "start": 3}])";

test::ModFiles scripted(const std::string& script, const std::string& id = "test.script",
                        const std::string& more = std::string{kVariables}) {
    test::ModFiles files = test::mod_files(id, "", more);
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = std::format(R"({{"title": "Title of {}", "hello": "Hello from {}", "loan": "A loan"}})", id, id);
        }
    }
    files.emplace_back("script/main.lua", script);
    return files;
}

std::shared_ptr<const mods::Mod> mod_of(const std::string& script, const std::string& id = "test.script",
                                        const std::string& more = std::string{kVariables}) {
    const mods::ReadMod read = test::read_mod(scripted(script, id, more));
    if (!read.mod) {
        INFO((read.problems.empty() ? std::string{} : read.problems.front().sentence(Language::english)));
        REQUIRE(read.mod);
    }
    return read.mod;
}

std::string mistake(const mods::ReadMod& read) {
    REQUIRE_FALSE(read.mod);
    REQUIRE_FALSE(read.problems.empty());
    return read.problems.front().sentence(Language::english);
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

// A game with these scripts; a turn is ended without the rules of the turn itself.
struct Played {
    explicit Played(const std::vector<std::shared_ptr<const mods::Mod>>& mods) : scripts(mods::scripts_of(mods)) {}
    explicit Played(const std::string& script) : Played(std::vector{mod_of(script)}) {}

    mods::ScriptsStep begin() { return kept(mods::run_scripts(scripts, game, rules(), GameMode::remake, true)); }
    mods::ScriptsStep turn() {
        ++game.stardate;
        return kept(mods::run_scripts(scripts, game, rules(), GameMode::remake));
    }
    [[nodiscard]] std::int64_t money(int empire) const {
        return static_cast<std::int32_t>(game.players.u32(empire, kTreasury));
    }
    void set_money(int empire, std::int32_t amount) {
        game.players.w32(empire, kTreasury, static_cast<std::uint32_t>(amount));
    }
    [[nodiscard]] std::int64_t value(std::string_view id, std::size_t script = 0) const {
        const auto& all = scripts.at(script).mod->variables;
        const auto at = std::ranges::find(all, id, &mods::ScriptVariable::id);
        REQUIRE(at != all.end());
        return scripts.at(script).values.at(static_cast<std::size_t>(at - all.begin()));
    }
    [[nodiscard]] bool stopped(std::size_t script = 0) const {
        return scripts.at(script).end == mods::ScriptEnd::fault;
    }

    mods::GameScripts scripts;
    sim::TurnState game = new_game();

private:
    static mods::ScriptsStep kept(mods::ScriptsStep step) {
        CHECK(step.machine_fault.empty());
        return step;
    }
};

std::string on_end(const std::string& body) {
    return "on('turn_end', function(event) " + body + " end)";
}

bool same_game(const sim::TurnState& a, const sim::TurnState& b) {
    const auto same = [](const sim::RecordTable& x, const sim::RecordTable& y) {
        return std::ranges::equal(x.bytes(), y.bytes()) && x.marks() == y.marks();
    };
    return same(a.players, b.players) && same(a.colonies, b.colonies) && same(a.planets, b.planets) &&
           same(a.stars, b.stars) && same(a.leaders, b.leaders) && same(a.ships, b.ships) &&
           a.rng.seed() == b.rng.seed();
}

mods::ReadScripts again(const mods::GameScripts& scripts) {
    return mods::read_scripts(mods::script_files(scripts), mods::script_lines(scripts), *test::shipped_rules().numbers,
                              test::shipped_limits());
}

}  // namespace

// ---- the file ----

TEST_CASE("mod script: the file brings a script with its flags and counters", "[mods][script]") {
    const auto mod = mod_of(on_end("act.set_flag('seen', true)"));
    CHECK(mod->script.starts_with("on('turn_end'"));
    REQUIRE(mod->variables.size() == 15);  // one for each of 13 empires, and two
    CHECK(mod->variables[0].id == "debt_1");
    CHECK(mod->variables[12].id == "debt_13");
    CHECK(mod->variables[13].id == "seen");
    CHECK_FALSE(mod->variables[13].counter);
    CHECK(mod->variables[14].start == 3);
    CHECK(mod->variables[14].limits.min == -5);
    CHECK(mods::script_mark(*mod) == sha256_hex(std::span<const std::uint8_t>{mod->carried}));
    CHECK_FALSE(mod->carried.empty());
    // A mod without one has nothing of it.
    const auto plain = test::read_mod(test::mod_files("test.plain", R"("council.interval": 20)"));
    REQUIRE(plain.mod);
    CHECK(plain.mod->script.empty());
    CHECK(plain.mod->carried.empty());
    CHECK(mods::script_mark(*plain.mod).empty());
}

TEST_CASE("mod script: what is wrong in the file is said with its place", "[mods][script][security]") {
    const auto with = [](const std::string& variables) {
        return mistake(test::read_mod(scripted("local a = 1", "test.script", "\"variables\": " + variables)));
    };
    CHECK_THAT(with(R"([{"id": "Debt", "type": "flag"}])"), ContainsSubstring("small letters, digits and _"));
    CHECK_THAT(with(R"([{"id": "debt", "type": "text"}])"), ContainsSubstring("must be \"flag\" or \"counter\""));
    CHECK_THAT(with(R"([{"id": "debt"}])"), ContainsSubstring("\"type\" is missing"));
    CHECK_THAT(with(R"([{"id": "debt", "type": "flag", "max": 3}])"), ContainsSubstring("a flag has no \"max\""));
    CHECK_THAT(with(R"([{"id": "debt", "type": "counter", "min": 5, "max": 3}])"), ContainsSubstring("smaller number"));
    CHECK_THAT(with(R"([{"id": "debt", "type": "counter", "max": 1000000001}])"),
               ContainsSubstring("from -1000000000 to 1000000000"));
    CHECK_THAT(with(R"([{"id": "debt", "type": "counter", "max": 5, "start": 6}])"), ContainsSubstring("from 0 to 5"));
    CHECK_THAT(with(R"([{"id": "a", "type": "flag"}, {"id": "a", "type": "flag"}])"),
               ContainsSubstring("stands twice"));
    // A name of its own that looks like one for each empire.
    CHECK_THAT(with(R"([{"id": "a_2", "type": "flag"}, {"id": "a", "type": "flag", "each_empire": true}])"),
               ContainsSubstring("\"a_2\" stands twice"));
    CHECK_THAT(with(R"([{"id": "a", "type": "flag", "each_empire": 1}])"), ContainsSubstring("true or false"));
    CHECK_THAT(with(std::format(R"([{{"id": "{}", "type": "flag", "each_empire": true}}])", std::string(38, 'a'))),
               ContainsSubstring("at most 37 characters"));
    std::string many;
    for (int n = 0; n < 65; ++n) {
        many += std::format("{}{{\"id\": \"v{}\", \"type\": \"flag\"}}", n == 0 ? "[" : ", ", n);
    }
    CHECK_FALSE(with(many + "]").empty());

    // The text itself: only its signs are looked at, with the line.
    CHECK_THAT(mistake(test::read_mod(scripted("local a = 1\nlocal b = '\xE2\x80\xAE'"))),
               ContainsSubstring("script/main.lua, line 2"));
    CHECK_THAT(mistake(test::read_mod(scripted(""))), ContainsSubstring("the script is empty"));
    CHECK_THAT(mistake(test::read_mod(scripted(std::string(70'000, ' ')))), ContainsSubstring("script/main.lua"));
    // A broken one is a mod all the same: nothing of it runs before the player has said yes.
    CHECK(test::read_mod(scripted("this is no Lua")).mod);

    // Variables without a script, and a script in the wrong place.
    auto files = scripted("x");
    files.back().first = "scripts/main.lua";
    CHECK_THAT(mistake(test::read_mod(files)), ContainsSubstring("are script/main.lua and script/window.lua"));
    files.pop_back();
    CHECK_THAT(mistake(test::read_mod(files)), ContainsSubstring("there is no script/main.lua"));
}

TEST_CASE("mod script: what every save would hold has a limit", "[mods][script][security]") {
    auto files = scripted("local a = 1");
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = R"({"title": "T")";
            for (int n = 0; n < 200; ++n) {
                text += std::format(R"(, "t{}": "{}")", n, std::string(3000, 'x'));
            }
            text += "}";
        }
    }
    CHECK_THAT(mistake(test::read_mod(files)), ContainsSubstring("at most 524288 are allowed"));
    files.pop_back();  // without the script no save holds them
    for (auto& [name, text] : files) {
        if (name == "mod.json") {
            text = scripted("x", "test.script", "").front().second;
        }
    }
    CHECK(test::read_mod(files).mod);
}

// ---- moments, questions, orders ----

TEST_CASE("mod script: it hears of the start and the end of a turn", "[mods][script]") {
    Played p(
        "on('turn_start', function(e) act.add('count', 10 * e.turn) end)\n"
        "on('turn_end', function(e) act.add('count', e.turn) if game.turn() ~= e.turn then error('x') end end)");
    CHECK(p.begin().news.empty());
    CHECK(p.value("count") == 3 + 10);
    (void)p.turn();
    CHECK(p.value("count") == 13 + 1 + 20);
    (void)p.turn();
    CHECK(p.value("count") == 34 + 2 + 30);
    CHECK_FALSE(p.stopped());
}

TEST_CASE("mod script: every question has an answer about each empire", "[mods][script]") {
    Played p(on_end(R"(
local n = game.empires()
if n ~= 3 then error('empires') end
if not game.person(1) or game.person(2) then error('person') end
for who = 1, n do
  if game.eliminated(who) then error('eliminated') end
  if game.treasury(who) ~= 100 * who then error('treasury') end
  if game.colonies(who) < 1 or game.population(who) < 1 or game.systems(who) < 1 then error('colonies') end
  if game.income(who) == nil or game.fleet_strength(who) < 0 or game.buildings(who, 7) < 0 then error('numbers') end
  if game.has_technology(who, 1) == nil then error('technology') end
  for whom = 1, n do
    if who ~= whom and (game.at_war(who, whom) or game.in_contact(who, whom) or game.treaty(who, whom) ~= 'none') then
      error('two')
    end
  end
end
if game.flag('seen') or game.counter('count') ~= 3 or game.counter('debt_13') ~= 0 then error('own') end
act.set_flag('seen', true))"));
    for (int e = 0; e < 3; ++e) {
        p.set_money(e, 100 * (e + 1));
    }
    (void)p.turn();
    CHECK_FALSE(p.stopped());
    CHECK(p.value("seen") == 1);  // it came to its end
}

TEST_CASE("mod script: the orders do what they say, and the journal has them", "[mods][script]") {
    Played p(on_end(R"(
act.give_money(1, 50) act.give_money(2, -30) act.give_technology(2, 44)
act.change_relation(1, 2, 20) act.set_flag('seen', true) act.add('count', 2000) act.tell(1, 'hello'))"));
    p.set_money(0, 100);
    p.set_money(1, 100);
    Played before(on_end("act.set_flag('seen', game.has_technology(2, 44))"));
    (void)before.turn();
    REQUIRE(before.value("seen") == 0);
    const std::uint32_t seed = p.game.rng.seed();
    const mods::ScriptsStep step = p.turn();
    CHECK_FALSE(p.stopped());
    CHECK(p.money(0) == 150);
    CHECK(p.money(1) == 70);
    CHECK(p.value("seen") == 1);
    CHECK(p.value("count") == 1000);  // kept inside its limits
    CHECK(step.game_changed);
    CHECK(step.journal.size() == 4);
    CHECK(step.news == std::vector<mods::ScriptNews>{{.script = 0, .empire = 0, .text = "hello"}});
    CHECK(p.game.rng.seed() == seed);  // none draws from the random numbers of the game
    Played q(on_end("act.set_flag('seen', game.has_technology(2, 44))"));
    q.game = p.game;
    (void)q.turn();
    CHECK(q.value("seen") == 1);
}

TEST_CASE("mod script: a wrong name or number never reaches the game", "[mods][script][security]") {
    // A question ends the script, an order says no and it goes on.
    for (const char* wrong : {"game.treasury(0)",      "game.treasury(4)",
                              "game.treasury(-1)",     "game.treasury(99)",
                              "game.treasury(100)",    "game.treasury(1.0)",
                              "game.treasury('1')",    "game.treasury()",
                              "game.person(4)",        "game.at_war(1, 1)",
                              "game.treaty(1, 4)",     "game.buildings(1, 0)",
                              "game.buildings(1, 49)", "game.has_technology(1, 212)",
                              "game.flag('count')",    "game.counter('seen')",
                              "game.counter('debt')",  "game.counter('debt_14')",
                              "game.flag('none')",     "act.give_money(1, 1000001)",
                              "act.tell(1, 'No')"}) {
        INFO(wrong);
        Played p(on_end("act.give_money(1, 5) local x = " + std::string{wrong}));
        const auto before = p.game;
        const mods::ScriptsStep step = p.turn();
        CHECK(p.stopped());
        CHECK(p.money(0) == static_cast<std::int32_t>(before.players.u32(0, kTreasury)));  // the first order is dropped
        REQUIRE(step.news.size() == 1);
        CHECK(step.news[0].stopped);
    }
    for (const char* refused : {"act.give_money(4, 5)", "act.give_technology(1, 212)", "act.change_relation(2, 2, 5)",
                                "act.set_flag('none', true)", "act.add('seen', 1)",
                                // no technology, and the four that change the government for good
                                "act.give_technology(1, 0)", "act.give_technology(1, 42)", "act.give_technology(1, 65)",
                                "act.give_technology(1, 77)", "act.give_technology(1, 92)", "act.tell(1, 'no_text')",
                                "act.tell(2, 'hello')", "act.tell(4, 'hello')"}) {
        INFO(refused);
        Played p(on_end("local ok, why = " + std::string{refused} +
                        " if ok ~= false or why ~= 'the game refuses it now' then error('x') end act.add('count', 1)"));
        const auto before = p.game;
        const mods::ScriptsStep step = p.turn();
        CHECK_FALSE(p.stopped());
        CHECK(p.value("count") == 4);
        CHECK(step.news.empty());
        CHECK_FALSE(step.game_changed);
        ++p.game.stardate;
        --p.game.stardate;
        CHECK(same_game(p.game, before));
    }
}

TEST_CASE("mod script: what only campaigns have is not there", "[mods][script][security]") {
    Played p("if API_VERSION ~= 2 then error('version') end\n" + on_end(R"(
for _, name in ipairs({'map', 'difficulty', 'goal_state', 'owns_star', 'explored', 'ships_at', 'has_leader'}) do
  if game[name] ~= nil then error(name) end
end
for _, name in ipairs({'message', 'show_goal', 'end_goal', 'end_map', 'give_leader', 'give_building', 'reveal_star',
    'set_treaty', 'lock_treaty', 'declare_war'}) do
  if act[name] ~= nil then error(name) end
end
if io or os or require or load or dofile or debug or package or coroutine or math.random then error('library') end
act.set_flag('seen', true))"));
    (void)p.turn();
    CHECK_FALSE(p.stopped());
    CHECK(p.value("seen") == 1);
    for (const char* moment : {"battle_start", "battle_round", "goal_reached"}) {
        INFO(moment);
        Played q("on('" + std::string{moment} + "', function() end)");
        const mods::ScriptsStep step = q.turn();
        CHECK(q.stopped());
        CHECK(step.news.size() == 1);
    }
}

// The journal holds the player's own orders and has an end.
TEST_CASE("mod script: the journal gets the changes, and not more than it can bear", "[mods][script]") {
    Played idle(on_end("for i = 1, 60 do act.give_money(1, 0) end"));
    idle.set_money(0, 100);
    CHECK(idle.turn().journal.empty());
    Played broke(on_end("for i = 1, 60 do act.give_money(1, -5) end"));  // below 0 nothing more is taken
    broke.set_money(0, 12);
    CHECK(broke.turn().journal.size() == 3);
    std::vector<std::shared_ptr<const mods::Mod>> all;
    for (int n = 0; n < 8; ++n) {
        all.push_back(mod_of(on_end("for i = 1, 60 do act.give_money(1, 1) end"), std::format("test.m{}", n)));
    }
    Played busy(all);
    busy.set_money(0, 0);
    CHECK(busy.turn().journal.size() == mods::kMostJournalLines);
    CHECK(busy.money(0) == 480);  // all of them are carried out
}

// ---- several at once ----

TEST_CASE("mod script: one after the other, each sees what those before it have done", "[mods][script]") {
    const auto adds = [](const std::string& id) {
        return mod_of(
            "on('turn_end', function() act.add('count', game.treasury(1)) act.give_money(1, 100) end)\n"
            "on('turn_start', function() act.add('count', game.treasury(1)) act.tell(1, 'hello') end)",
            id);
    };
    Played p({adds("test.a"), adds("test.b")});
    p.set_money(0, 0);
    const mods::ScriptsStep step = p.turn();
    // Both ends come before both starts: 0 and 200, then 100 and 200. Presents add up.
    CHECK(p.value("count", 0) == 3 + 0 + 200);
    CHECK(p.value("count", 1) == 3 + 100 + 200);
    CHECK(p.money(0) == 200);
    REQUIRE(step.news.size() == 2);
    CHECK(step.news[0].script == 0);
    CHECK(step.news[1].script == 1);
    // The other way round it is the other mod that sees nothing.
    std::ranges::reverse(p.scripts);
    CHECK(p.value("count", 0) == 303);
}

TEST_CASE("mod script: the first fault ends this one alone", "[mods][script]") {
    Played p({mod_of(on_end("act.give_money(1, 5) act.set_flag('seen', true) error('mine')"), "test.bad"),
              mod_of("this is no Lua", "test.broken"), mod_of(on_end("act.give_money(1, 7)"), "test.good")});
    p.set_money(0, 0);
    const mods::ScriptsStep step = p.turn();
    CHECK(p.money(0) == 7);
    CHECK(p.stopped(0));
    CHECK(p.value("seen", 0) == 0);  // nothing of the event that failed
    REQUIRE(p.scripts[0].state.stop);
    CHECK(p.scripts[0].state.stop->turn == 1);
    CHECK(p.scripts[0].state.stop->event == scripting::Event::turn_end);
    CHECK(p.stopped(1));
    CHECK_FALSE(p.stopped(2));
    CHECK(std::ranges::count(step.news, true, &mods::ScriptNews::stopped) == 2);
    // Told once, and never called again.
    CHECK(p.turn().news.empty());
    CHECK(p.money(0) == 14);
}

TEST_CASE("mod script: at most eight count in a game", "[mods][script]") {
    std::vector<std::shared_ptr<const mods::Mod>> all;
    for (int n = 0; n < 10; ++n) {
        all.push_back(mod_of("local a = 1", std::format("test.m{}", n)));
    }
    const auto plain = test::read_mod(test::mod_files("test.plain", ""));
    all.insert(all.begin(), plain.mod);
    const mods::GameScripts scripts = mods::scripts_of(all);
    REQUIRE(scripts.size() == mods::kMostScripts);
    CHECK(scripts.front().mod->head.id == "test.m0");  // one without a script takes no place
}

// ---- limits ----

TEST_CASE("mod script: the limits count for each mod", "[mods][script][security]") {
    using scripting::Fault;
    const auto fault_of = [](const std::string& script) {
        Played p({mod_of(script, "test.greedy"), mod_of(on_end("act.set_flag('seen', true)"), "test.other")});
        (void)p.turn();
        CHECK(p.value("seen", 1) == 1);  // the other one has its own share
        const auto& stop = p.scripts[0].state.stop;
        return stop ? stop->fault : Fault::none;
    };
    CHECK(fault_of(on_end("while true do end")) == Fault::instructions);
    CHECK(fault_of(on_end("pcall(function() while true do end end)")) == Fault::instructions);
    CHECK(fault_of(on_end("local t = {} for i = 1, 1e9 do t[i] = {i} end")) != Fault::none);
    CHECK(fault_of(on_end("for i = 1, 65 do act.add('count', 1) end")) == Fault::error);
    CHECK(fault_of(on_end("for i = 1, 64 do act.add('count', 1) end")) == Fault::none);
    static_assert(scripting::kModLimits.instructions_per_turn * mods::kMostScripts ==
                  scripting::Limits{}.instructions_per_turn);

    // One message in an event and two in a turn: more is no fault, the game says no.
    Played p(
        "local function tell(e) for i = 1, 3 do if act.tell(1, 'hello') then act.add('count', 1) end end end\n"
        "on('turn_end', tell) on('turn_start', tell)");
    CHECK(p.turn().news.size() == 2);
    CHECK_FALSE(p.stopped());
    CHECK(p.value("count") == 5);
}

// Each message is a box to click away: all mods together have eight at the end of a turn, whoever comes first.
TEST_CASE("mod script: a person gets at most eight messages at the end of a turn", "[mods][script]") {
    const std::string talks =
        "local function tell() if act.tell(1, 'hello') then act.add('count', 1) else act.add('count', 100) end end\n"
        "on('turn_end', tell) on('turn_start', tell)";
    std::vector<std::shared_ptr<const mods::Mod>> five;
    for (int n = 0; n < 5; ++n) {
        five.push_back(mod_of(talks, std::format("test.m{}", n)));
    }
    Played p(five);
    CHECK(p.begin().news.size() == 5);
    const mods::ScriptsStep step = p.turn();
    CHECK(step.news.size() == static_cast<std::size_t>(mods::kMostMessages));
    // Five ends and three starts are heard; the last two are told no, and that is no fault of theirs.
    CHECK(p.value("count", 2) == 3 + 1 + 1 + 1);
    CHECK(p.value("count", 3) == 3 + 1 + 1 + 100);
    CHECK(p.value("count", 4) == 3 + 1 + 1 + 100);
    CHECK_FALSE(p.stopped(4));
    CHECK(p.turn().news.size() == static_cast<std::size_t>(mods::kMostMessages));  // each turn anew
}

// 5
TEST_CASE("mod script: one that does not start is told at the right turn", "[mods][script]") {
    Played p("this is no Lua");
    CHECK(p.begin().news.size() == 1);
    REQUIRE(p.scripts[0].state.stop);
    CHECK(p.scripts[0].state.stop->turn == 1);  // there is no turn 0
    CHECK(p.scripts[0].state.stop->event == scripting::Event::turn_start);
    Played later("this is no Lua");
    later.game.stardate += 6;
    CHECK(later.turn().news.size() == 1);
    REQUIRE(later.scripts[0].state.stop);
    CHECK(later.scripts[0].state.stop->turn == 7);
    CHECK(later.scripts[0].state.stop->event == scripting::Event::turn_end);
}

TEST_CASE("mod script: Classic runs none and does not look at the text", "[mods][script][classic]") {
    Played p({mod_of("this is no Lua", "test.broken"), mod_of(on_end("act.give_money(1, 5)"), "test.good")});
    const auto before = p.game;
    for (const bool begins : {true, false}) {
        const auto step = mods::run_scripts(p.scripts, p.game, rules(), GameMode::classic, begins);
        CHECK(step.news.empty());
        CHECK(step.journal.empty());
        CHECK_FALSE(step.game_changed);
    }
    CHECK(same_game(p.game, before));
    CHECK_FALSE(p.stopped(0));  // not even found broken
}

TEST_CASE("mod script: one that only asks changes nothing", "[mods][script]") {
    Played p(on_end("local x = game.treasury(1) + game.income(2) + game.population(3) + game.fleet_strength(1)"));
    const auto before = p.game;
    const mods::ScriptsStep step = p.turn();
    CHECK_FALSE(step.game_changed);
    CHECK(same_game(p.game, before));
}

// ---- the save ----

TEST_CASE("mod script: without a script a save holds nothing", "[mods][script][saves]") {
    CHECK(mods::script_files({}).empty());
    CHECK(mods::script_lines({}).empty());
    const auto none = mods::read_scripts({}, {}, *test::shipped_rules().numbers, test::shipped_limits());
    CHECK(none.scripts.empty());
    CHECK(none.lost == 0);
}

TEST_CASE("mod script: saved and loaded before every turn, the same game comes out", "[mods][script][saves]") {
    // Whoever has been in debt for three turns gets a loan once.
    const std::string loan = R"(on('turn_end', function()
  for who = 1, game.empires() do
    local debt = 'debt_' .. who
    if game.treasury(who) < 0 then act.add(debt, 1) end
    if game.counter(debt) == 2 then act.give_money(who, 200) act.tell(who, 'loan') end
  end
end))";
    const std::vector mods{mod_of(loan, "test.loan"), mod_of(on_end("error('x')"), "test.bad")};
    const auto play = [&](bool pieces) {
        Played p(mods);
        std::vector<mods::ScriptNews> news;
        const auto take = [&news](const mods::ScriptsStep& step) {
            news.insert(news.end(), step.news.begin(), step.news.end());
        };
        take(p.begin());
        for (int n = 0; n < 6; ++n) {
            if (pieces) {
                Played dropped = p;
                (void)dropped.turn();
                const mods::ReadScripts read = again(p.scripts);
                REQUIRE(read.lost == 0);
                REQUIRE(read.scripts.size() == p.scripts.size());
                CHECK(mods::script_lines(read.scripts) == mods::script_lines(p.scripts));
                CHECK(mods::script_files(read.scripts) == mods::script_files(p.scripts));
                p.scripts = read.scripts;
            }
            p.set_money(0, n < 3 ? -20 : 10);
            take(p.turn());
        }
        return std::pair{std::move(p), std::move(news)};
    };
    const auto [whole, news] = play(false);
    const auto [cut, cut_news] = play(true);
    CHECK(same_game(whole.game, cut.game));
    CHECK(mods::script_lines(whole.scripts) == mods::script_lines(cut.scripts));
    CHECK(news == cut_news);
    REQUIRE(news.size() == 2);
    CHECK(news[0].stopped);
    CHECK(news[1] == mods::ScriptNews{.script = 0, .empire = 0, .text = "loan"});
    CHECK(whole.value("debt_1") == 3);
}

TEST_CASE("mod script: whatever stands in a save, it is read, and the script ends when it is not right",
          "[mods][script][saves][security]") {
    Played p({mod_of(on_end("act.add('count', 1)"), "test.a"), mod_of(on_end("act.add('count', 2)"), "test.b")});
    (void)p.turn();
    const auto files = mods::script_files(p.scripts);
    const std::vector<std::string> good = mods::script_lines(p.scripts);
    REQUIRE(good.size() == 4);
    const auto read = [&](const std::vector<std::uint8_t>& f, const std::vector<std::string>& lines) {
        return mods::read_scripts(f, lines, *test::shipped_rules().numbers, test::shipped_limits());
    };
    const auto ends = [&](std::size_t line, const std::string& instead) {
        std::vector<std::string> lines = good;
        lines[line] = instead;
        const mods::ReadScripts out = read(files, lines);
        CHECK(out.lost == 0);
        REQUIRE(out.scripts.size() == 2);
        CHECK(out.scripts[1].runs());  // the other one is not touched
        CHECK(out.scripts[1].values == p.scripts[1].values);
        CHECK(out.scripts[0].values == mods::scripts_of(std::vector{p.scripts[0].mod})[0].values);
        return out.scripts[0].end == mods::ScriptEnd::other_program && out.scripts[0].ended_now;
    };
    REQUIRE(read(files, good).scripts[0].runs());
    const std::string mark = mods::script_mark(*p.scripts[0].mod);
    CHECK(ends(0, std::format("script {} {} runs 1 2 0 1", mark, mods::kScriptRules + 1)));  // other prices and limits
    CHECK(ends(0, std::format("script {} {} runs 1 2 0 1", sha256_hex("x"), mods::kScriptRules)));  // another text
    CHECK(ends(0, std::format("script {} {} walks 1 2 0 1", mark, mods::kScriptRules)));
    CHECK(ends(0, std::format("script {} {} runs 1 2 0", mark, mods::kScriptRules)));
    CHECK(ends(0, std::format("script {} {} runs -1 2 0 1", mark, mods::kScriptRules)));
    CHECK(ends(0, std::format("script {} 1 stopped 1 2 0 1", mark)));  // without its stop
    CHECK(ends(1, "value count 1001"));                                // outside of its limits
    CHECK(ends(1, "value none 1"));
    CHECK(ends(1, "value count x"));
    CHECK(ends(1, "stop error turn_end 1"));
    CHECK(ends(1, "word"));

    // Lines without files, files without lines, damaged files: the game is loaded, and the player is told.
    CHECK(read({}, good).lost == 2);
    const auto bare = read(files, {});
    REQUIRE(bare.scripts.size() == 2);
    CHECK(bare.scripts[0].ended_now);
    CHECK(bare.scripts[1].ended_now);
    for (std::size_t at = 0; at < files.size(); at += 97) {
        std::vector<std::uint8_t> bad = files;
        bad[at] ^= 0x20U;
        const auto out = read(bad, good);
        for (const mods::GameScript& s : out.scripts) {
            CHECK(s.values.size() == s.mod->variables.size());
        }
        CHECK(out.scripts.size() + out.lost >= 1);
    }
    CHECK(read(std::vector<std::uint8_t>(mods::kMostScriptFiles + 1, 0), good).scripts.empty());
}

// A save is loaded before the player is asked about its scripts. What does not belong there is not even read.
TEST_CASE("mod script: a save carries nothing but the script and its words", "[mods][script][saves][security]") {
    auto carried = std::make_shared<mods::Mod>(*mod_of(on_end("act.add('count', 1)")));
    auto whole = scripted(on_end("act.add('count', 1)"));
    whole.emplace_back("rules/numbers.json", R"({"set": {"council.interval": 20}})");
    carried->carried = test::mod_bytes(whole);
    const auto lost = [&carried] {
        const mods::ReadScripts read = again(mods::scripts_of(std::vector<std::shared_ptr<const mods::Mod>>{carried}));
        return read.scripts.empty() && read.lost == 1;
    };
    CHECK(lost());
    // More than this program ever writes: above kMostCarried, but not above what the file around it may have.
    test::ModFiles large = scripted(on_end("act.add('count', 1)"));
    for (auto& [name, text] : large) {
        if (name.starts_with("text/")) {
            text += std::string(270'000, ' ');
        }
    }
    CHECK(test::read_mod(large).mod == nullptr);  // nor does it write such a one
    carried->carried = test::mod_bytes(large);
    CHECK(lost());
    const std::vector<std::string> log = log::recent_lines();
    CHECK(std::ranges::any_of(log, [](const std::string& line) {  // before it is read, which would find it, too
        return line.find("text/") != std::string::npos && line.find("is too large") != std::string::npos;
    }));
    carried->carried = test::mod_bytes(scripted(on_end("act.add('count', 1)")));
    CHECK_FALSE(lost());
}

// ---- the trial of the tool ----

TEST_CASE("mod script: the trial of the tool finds what is reached", "[mods][script]") {
    const auto tried = [](const std::string& script) { return mods::try_script(*mod_of(script)); };
    const mods::ScriptReport good = tried(on_end("if game.treasury(1) > 5 then act.give_money(1, 5) end"));
    CHECK(good.problems.empty());
    CHECK(good.events == std::vector<std::string>{"turn_end"});
    CHECK(good.instructions > 0);
    CHECK_FALSE(good.cut_short);

    const auto problem = [&](const std::string& script) {
        const mods::ScriptReport report = tried(script);
        REQUIRE(report.problems.size() == 1);
        return report.problems.front();
    };
    CHECK_THAT(problem("local a = 1\nthis is no Lua").sentence(Language::english),
               ContainsSubstring("script/main.lua, line 2"));
    CHECK_THAT(problem(on_end("game.tresury(1)")).sentence(Language::english), ContainsSubstring("line 1"));
    CHECK_FALSE(problem(on_end("game.tresury(1)")).warning);
    CHECK_THAT(problem(on_end("local x = game.counter('none')")).text.en,
               ContainsSubstring("there is no none in \"variables\""));
    CHECK_THAT(problem(on_end("act.tell(1, 'no_text')")).text.en, ContainsSubstring("there is no text no_text"));
    // One that needs certain answers may never happen: a note with its turn.
    const auto late = problem(on_end("if event.turn == 37 then error('late') end"));
    CHECK(late.warning);
    CHECK_THAT(late.text.en, ContainsSubstring("in turn 37"));
    CHECK(tried(on_end("while true do end")).problems.size() == 1);
    // As in the game a message to a computer empire is told no, and a script may count on it.
    CHECK(
        tried(on_end("if not game.person(2) and act.tell(2, 'hello') then error('unexpected') end")).problems.empty());
    CHECK(tried(on_end("if not act.tell(1, 'hello') then error('unexpected') end")).problems.empty());
}

// A game begun with the first version of the scripts of mods (0.169): saved there, played on here. The number of
// instructions was measured with that program (openmoo2-tool mod check, 3771 for the event): what it asks for, what it
// reads in an error and what it costs is the same, so the same script ends at the same place.
TEST_CASE("mod script: a game with the rules of the first version runs on the same", "[mods][script][saves]") {
    const auto mod = mod_of(R"(on("turn_end", function(event)
  local names = {}
  for _, name in ipairs({ "tell", "show", "give_money", "message" }) do names[#names + 1] = name .. tostring(act[name] ~= nil) end
  local _, why = pcall(function() act.more = 1 end)
  local text = table.concat(names, ",") .. API_VERSION .. why .. string.rep("x", 500)
  act.add("count", #text)
end))",
                            "test.old", R"("variables": [{"id": "count", "type": "counter", "max": 1000000}])");
    Played p(std::vector{mod});
    std::vector<std::string> lines = mods::script_lines(p.scripts);
    REQUIRE(lines.size() == 1);
    lines[0] = std::format("script {} 1 runs 0 0 0 0", mods::script_mark(*mod));
    mods::ReadScripts read = mods::read_scripts(mods::script_files(p.scripts), lines, *test::shipped_rules().numbers,
                                                test::shipped_limits());
    REQUIRE(read.scripts.size() == 1);
    REQUIRE(read.scripts[0].runs());
    CHECK_FALSE(read.scripts[0].ended_now);
    p.scripts = std::move(read.scripts);
    (void)p.turn();
    CHECK_FALSE(p.stopped());
    CHECK(p.scripts[0].state.instructions == scripting::kEventCost + 3771);
    CHECK(p.value("count") == 585);  // "showfalse", version 1, the words of the error
    // It stays so in the next save, which the older program could load again.
    CHECK(mods::script_lines(p.scripts)[0].starts_with(std::format("script {} 1 runs ", mods::script_mark(*mod))));
    // A new game has the new list.
    Played now(std::vector{mod});
    (void)now.turn();
    CHECK(now.value("count") == 584);
    CHECK(mods::script_lines(now.scripts)[0].starts_with(
        std::format("script {} {} runs ", mods::script_mark(*mod), mods::kScriptRules)));
}
