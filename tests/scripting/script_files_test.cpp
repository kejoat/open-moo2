// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A script of several files (#2953): use("NAME") in the closed room. Order, once, circles, limits and the place of a
// mistake. The file of a mod, its save and the trial of the tool: tests/mods/mod_script_files_test.cpp.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "fake_campaign.hpp"
#include "openmoo2/scripting/lua_engine.hpp"
#include "openmoo2/scripting/page.hpp"
#include "openmoo2/scripting/script_host.hpp"

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::StartsWith;
using namespace openmoo2;
using namespace openmoo2::scripting;
using openmoo2::scripting::test::FakeCampaign;

namespace {

using Lib = std::vector<LibFile>;

EngineResult load(const std::string& main, const Lib& lib, const Limits& limits = kModLimits) {
    return make_lua_engine()->load({main, lib}, limits);
}

// One event of a mod; `place` gets where its last call of the game stood.
EngineResult run(const std::string& main, const Lib& lib, std::string* place = nullptr) {
    const FakeCampaign game;
    ApiSession session(game, kMaxModMessages, kMaxCommands, Owner::mod);
    EngineResult result =
        make_lua_engine()->run({main, lib}, {.event = Event::turn_end, .turn = 7}, session, kModLimits);
    if (place != nullptr) {
        *place = std::format("{}:{}", session.file(), session.line());
    }
    return result;
}

std::string on_end(const std::string& body) {
    return "on('turn_end', function(e) " + body + " end)";
}

}  // namespace

TEST_CASE("script files: each runs once, in the order of asking, and all get the same value", "[scripting][files]") {
    const Lib lib{{.name = "a", .text = "order = (order or '') .. 'a'\nlocal b = use('b')\nreturn { b = b, n = 0 }"},
                  {.name = "b", .text = "order = (order or '') .. 'b' return { n = 1 }"},
                  {.name = "late", .text = "order = order .. 'l' return game.turn()"},
                  {.name = "no", .text = "order = order .. 'n'"},
                  {.name = "off", .text = "order = order .. 'f' return false, 5"},
                  {.name = "spare", .text = "error('nobody asks for it')"}};
    const std::string main =
        "local a = use('a') local b = use('b') assert(order == 'ab' and a.b == b and use('a') == a)\n" +
        on_end(
            "assert(order == 'ab' and use('a') == a) a.n = a.n + 1 assert(use('a').n == 1)\n"
            "assert(use('late') == 7 and use('late') == 7)\n"
            "assert(use('no') == nil and use('no') == nil and select('#', use('no')) == 1)\n"
            "assert(use('off') == false and select('#', use('off')) == 1) assert(order == 'ablnf', order)");
    const EngineResult loaded = load(main, lib);
    CHECK(loaded.message == "");
    CHECK(loaded.fault == Fault::none);
    CHECK(loaded.used == 0b11U);
    CHECK(loaded.events == 1U << static_cast<unsigned>(Event::turn_end));
    // Every event begins anew, and does the same work.
    const EngineResult first = run(main, lib), second = run(main, lib);
    CHECK(first.message == "");
    CHECK(first.fault == Fault::none);
    CHECK(first.used == 0b1'1111U);
    CHECK(first.wrong_use.empty());
    CHECK(second.fault == Fault::none);
    CHECK(second.instructions == first.instructions);
}

TEST_CASE("script files: a mistake is told with its file and line", "[scripting][files]") {
    const Lib lib{{.name = "sums", .text = "local out = {}\nfunction out.half(n)\n  return n // zero\nend\nreturn out"},
                  {.name = "broken", .text = "local a = 1\nthis is no Lua"},
                  {.name = "stops", .text = "\n\nerror('here')"},
                  {.name = "asks", .text = "return function()\n  return game.treasury('player')\nend"}};
    const auto message = [&lib](const std::string& main) { return load(main, lib).message; };
    CHECK_THAT(message("local s = use('sums')\ns.half(4)"), StartsWith("lib/sums.lua:3: "));
    CHECK_THAT(message("\nuse('broken')"), StartsWith("lib/broken.lua:2: "));
    CHECK(message("use('stops')") == "lib/stops.lua:3: here");
    CHECK_THAT(message("\nlocal s = use('sums') s.third(3)"), StartsWith("main.lua:2: "));
    // A question of the game knows its place, too.
    std::string place;
    (void)run(on_end("use('asks')()"), lib, &place);
    CHECK(place == "lib/asks.lua:2");
    (void)run("local x = 1\n" + on_end("game.turn()"), lib, &place);
    CHECK(place == "main.lua:2");

    const ScriptPlace in_lib = place_of("lib/sums.lua:3: words: 4");
    CHECK(in_lib.file == "lib/sums.lua");
    CHECK(in_lib.line == 3);
    CHECK(in_lib.words == "words: 4");
    CHECK(place_of("main.lua:12: x").file == "main.lua");
    CHECK(place_of("line 12: x").file.empty());
    CHECK(place_of("line 12: x").line == 12);
    for (const char* none : {"lib/../a.lua:3: x", "lib/.lua:3: x", "lib/a.lua", "lib/a.lua:x: y", "lib/a", "lib/"}) {
        INFO(none);
        CHECK(place_of(none).line == 0);
        CHECK(place_of(none).words == none);
    }
}

TEST_CASE("script files: a file that is not there, and files that need each other", "[scripting][files][security]") {
    const Lib lib{{.name = "a", .text = "local b = use('b')\nreturn 1"},
                  {.name = "b", .text = "\nlocal a = use('a')\nreturn 2"},
                  {.name = "self", .text = "return use('self')"},
                  {.name = "bad", .text = "runs = (runs or 0) + 1 error('mine')"},
                  {.name = "one", .text = "return { f = function() return use('two') end }"},
                  {.name = "two", .text = "local one = use('one') return { one = one }"}};
    const auto wrong = [&lib](const std::string& main) {
        const EngineResult result = load(main, lib);
        CHECK(result.fault == Fault::error);
        CHECK(result.message == result.wrong_use);
        return result.message;
    };
    CHECK(wrong("\nuse('none')") == "main.lua:2: use(): there is no file script/lib/none.lua");
    for (const char* call : {"use()", "use(1)", "use(nil)", "use({})", "use('')", "use('../main')", "use('lib/a')",
                             "use('a.lua')", "use('A')", "use('a\\0')", "use(string.rep('a', 60000))"}) {
        INFO(call);
        CHECK_THAT(wrong(call), ContainsSubstring("must be a text of small letters, digits and _"));
    }
    CHECK(wrong("use('a')") == "lib/b.lua:2: use(): script/lib/a.lua and script/lib/b.lua need each other");
    CHECK(wrong("use('self')") == "lib/self.lua:1: use(): script/lib/self.lua needs itself");
    // Two that ask for each other only later, in their functions, are no circle.
    CHECK(load("assert(use('one').f().one == use('one'))", lib).message == "");

    // Whoever catches it goes on, and the author still hears of it.
    const EngineResult caught = load("assert(not pcall(use, 'none'))\nassert(not pcall(use, 'other'))", lib);
    CHECK(caught.fault == Fault::none);
    CHECK(caught.wrong_use == "main.lua:1: use(): there is no file script/lib/none.lua");
    // A file that has failed is not run again, and it is no circle.
    const EngineResult again = load(
        "assert(not pcall(use, 'bad')) local ok, why = pcall(use, 'bad')\n"
        "assert(not ok and runs == 1, runs) assert(why == 'use(): script/lib/bad.lua has ended with a mistake before', "
        "why)",
        lib);
    CHECK(again.message == "");
    CHECK(again.wrong_use.empty());
    // Behind a circle that was caught the others are as they were.
    CHECK(load("pcall(use, 'a') assert(use('one') and use('two'))", lib).message == "");
}

TEST_CASE("script files: pcall hides no limit, and compiling is charged", "[scripting][files][security]") {
    const Lib lib{{.name = "ends_not", .text = "while true do end"},
                  {.name = "grows", .text = "local t = {} for i = 1, 1e9 do t[i] = string.rep('x', 1000) .. i end"},
                  {.name = "long", .text = "--" + std::string(40'000, 'x')},
                  {.name = "loops", .text = "return function() while true do end end"}};
    for (const char* main :
         {"pcall(use, 'ends_not') while true do pcall(use, 'ends_not') end", "pcall(use, 'ends_not') done = true",
          "pcall(use('loops'))", "while true do pcall(use, 'none') end", "while true do use('loops') end"}) {
        INFO(main);
        CHECK(load(main, lib).fault == Fault::instructions);
    }
    Limits much = kModLimits;
    much.instructions = 50'000'000;
    CHECK(load("pcall(use, 'grows')", lib, much).fault == Fault::memory);

    // As much as it costs in main.lua, once.
    const std::uint64_t none = load("local x = 1", lib).instructions;
    const std::uint64_t once = load("use('long')", lib).instructions;
    const std::uint64_t twice = load("use('long') use('long')", lib).instructions;
    CHECK(once >= none + 160'000);
    CHECK(twice < once + 2'000);
    Limits few = kModLimits;
    few.instructions = 100'000;
    CHECK(load("local x = 1", lib, few).fault == Fault::none);  // a file that nobody asks for costs nothing
    CHECK(load("pcall(use, 'long')", lib, few).fault == Fault::instructions);
}

TEST_CASE("script files: sixteen inside each other fit, and deeper than the room is an error",
          "[scripting][files][security]") {
    const auto chain = [](const std::string& last) {
        Lib lib;
        for (std::size_t i = 0; i < kMostLibFiles; ++i) {
            lib.push_back({.name = std::format("f{}", i),
                           .text = i + 1 < kMostLibFiles ? std::format("return use('f{}') + 1", i + 1) : last});
        }
        return lib;
    };
    CHECK(load("assert(use('f0') == 15)", chain("return 0")).message == "");
    const EngineResult nested =
        load("use('f0')", chain("return " + std::string(199, '(') + "1" + std::string(199, ')')));
    CHECK(nested.fault == Fault::error);
    CHECK_THAT(nested.message, StartsWith("lib/f15.lua:1: "));
    CHECK(load("use('f0')", chain("local function f() return pcall(f) end return f() and 0 or 0")).fault ==
          Fault::none);
}

TEST_CASE("script files: a file may name a moment while the script loads, not later", "[scripting][files]") {
    const Lib lib{{.name = "ends", .text = "on('turn_end', function(e) assert(e.turn == 7) heard = true end)"}};
    const EngineResult loaded = load("use('ends')", lib);
    CHECK(loaded.fault == Fault::none);
    CHECK(loaded.events == 1U << static_cast<unsigned>(Event::turn_end));
    CHECK(run("use('ends')", lib).message == "");
    CHECK_THAT(run(on_end("use('ends')"), lib).message, ContainsSubstring("on() cannot be used while an event runs"));
}

TEST_CASE("script files: only mods have them, since the version in which they came", "[scripting][files][security]") {
    const Lib lib{{.name = "a", .text = "return 1"}};
    const auto engine = make_lua_engine();
    const auto passes = [&](const char* text, const Limits& limits) {
        const EngineResult result = engine->load({text, lib}, limits);
        INFO(result.message);
        return result.fault == Fault::none;
    };
    CHECK(passes("assert(use('a') == 1 and API_VERSION == 5)", {.owner = Owner::mod}));
    CHECK(passes("assert(use('a') == 1 and API_VERSION == 4)", {.owner = Owner::window}));
    for (int version = 1; version <= 4; ++version) {
        CHECK(passes("assert(use == nil)", {.owner = Owner::mod, .version = version}));
    }
    CHECK(passes("assert(use == nil)", {.owner = Owner::window, .version = 3}));
    CHECK(passes("assert(use == nil and API_VERSION == 1)", {.owner = Owner::campaign}));
}

// A shared file has what the script has that runs it, and nothing of the other one.
TEST_CASE("script files: a file gets the functions of the script that asks for it", "[scripting][files][security]") {
    const Lib lib{{.name = "both", .text = R"(return {
  window = function() return page ~= nil and game.own ~= nil and game.treasury == nil and act.give_money == nil end,
  rule = function() return page == nil and game.own == nil and game.treasury ~= nil and act.give_money ~= nil end })"}};
    CHECK(load("local b = use('both') assert(b.rule() and not b.window())", lib).message == "");
    const FakeCampaign facts;
    const auto engine = make_lua_engine();
    const std::string text = "local b = use('both') on('page', function() assert(b.window() and not b.rule()) end)";
    const FilledPage page = fill_page(*engine, {text, lib}, facts, {.event = Event::page, .turn = 1});
    CHECK(page.result.message == "");
    CHECK(page.listens);
    CHECK(page.result.used == 1U);
}

TEST_CASE("script files: the host looks at every file, and Classic at none", "[scripting][files][classic]") {
    const auto engine = make_lua_engine();
    ScriptHost host;
    const auto start = [&](Lib lib, GameMode mode = GameMode::remake, const std::string& main = "local a = 1") {
        return host.start(mode, main, *engine, kModLimits, std::move(lib));
    };
    CHECK(start({{.name = "a", .text = "return 1"}}) == "");
    CHECK_THAT(start({{.name = "a", .text = "local a = 1\nlocal b = '\xE2\x80\xAE'"}}), StartsWith("lib/a.lua:2: "));
    CHECK_THAT(start({{.name = "A", .text = "return 1"}}), ContainsSubstring("file 1 in lib has a name"));
    CHECK_THAT(start({{.name = "a", .text = "return 1"}, {.name = "a", .text = "return 2"}}),
               ContainsSubstring("file 2 in lib has a name"));
    Lib many;
    for (std::size_t i = 0; i <= kMostLibFiles; ++i) {
        many.push_back({.name = std::format("f{}", i), .text = "return 1"});
    }
    CHECK_THAT(start(many), ContainsSubstring("at most 16"));
    many.pop_back();
    CHECK(start(many) == "");
    // Together as much as one file may have.
    const std::string half(kMaxScriptBytes / 2, '\n');
    CHECK(start({{.name = "a", .text = half}}, GameMode::remake, half) == "");
    CHECK_THAT(start({{.name = "a", .text = half + "\n"}}, GameMode::remake, half), ContainsSubstring("at most 65536"));

    CHECK(start({{.name = "A", .text = "this is no Lua"}}, GameMode::classic) == "Classic runs no scripts");

    // Every event gets the files again.
    const std::string main = "on('turn_end', function() act.add('n', use('step')) end)";
    REQUIRE(start({{.name = "step", .text = "return 3"}}, GameMode::remake, main) == "");
    FakeCampaign game;
    host.notify({.event = Event::turn_end, .turn = 1}, game);
    host.notify({.event = Event::turn_end, .turn = 2}, game);
    CHECK_FALSE(host.state().stop);
    CHECK(game.counters["n"] == 6);
}
