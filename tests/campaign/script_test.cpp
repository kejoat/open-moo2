// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The script of a campaign (#159) without a program around it: its file, its lines in a save, the moments and orders on
// a made-up game, and the trial of the tools.
#include "openmoo2/campaign/script.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "campaign_support.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;

namespace {

constexpr int kTreasury = 0x32, kEliminated = 0x24;

std::string with_script(std::string json = test::small_campaign()) {
    return test::with(std::move(json), "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": [");
}

PackageFiles scripted(std::string script, std::string json = with_script()) {
    PackageFiles files = test::small_files(std::move(json));
    files.files.emplace_back("script/main.lua", std::move(script));
    std::ranges::sort(files.files);
    return files;
}

std::shared_ptr<const Package> opened(const PackageFiles& files, FilesFrom from = FilesFrom::author) {
    auto package = open_package(files, from);
    if (!package) {
        INFO(sentences_of(package.error()));
        REQUIRE(package.has_value());
    }
    return *package;
}

// A made-up game of three empires with a map whose script is `script`; turns are ended without the rules of the game.
struct Played {
    explicit Played(const std::string& script, const std::string& json = with_script())
        : package(opened(scripted(script, json))),
          station(package->campaign.station("first")),
          mission(make_mission(package->campaign, station->map, Level::normal)),
          state(start_map(start_run(*package, Level::normal, 1), mission)) {
        run.mark = script_mark(*package);
        game.num_players = 3;
        game.num_stars = 10;
        for (int c = 0; c < game.colonies.count(); ++c) {
            game.colonies.w8(c, 0, 0xFF);
        }
        game.players.w32(0, kTreasury, 100);
    }
    [[nodiscard]] ScriptedMap map() const {
        return {.package = *package, .station = *station, .mission = mission, .level = Level::normal};
    }
    sim::MissionStep begin() {
        MapScript script(map(), state, run);
        REQUIRE(script.start_fault().empty());
        return script.begin(game, nullptr);
    }
    // A turn with battles of so many rounds each at the star 3 between the empires 1 (the player is 0) and 0.
    sim::MissionStep turn(const std::vector<int>& battles = {}) {
        MapScript script(map(), state, run);
        for (const int rounds : battles) {
            const sim::BattleFight fight{.attacker = 1, .defender = 0, .star = 3};
            script.battle_begins(game, fight);
            script.battle_fought(game, fight, rounds);
        }
        ++game.stardate;
        sim::MissionStep step = script.end_turn(game, sim::UsualEnd::none, nullptr);
        CHECK(script.machine_fault().empty());
        return step;
    }
    [[nodiscard]] std::int64_t money() const { return static_cast<std::int32_t>(game.players.u32(0, kTreasury)); }

    std::shared_ptr<const Package> package;
    const Station* station;
    sim::Mission mission;
    sim::MissionState state;
    ScriptRun run{};
    sim::TurnState game{};
};

bool told(const sim::MissionStep& step, std::string_view text) {
    return std::ranges::any_of(step.news, [&](const sim::MissionNews& n) {
        return n.kind == sim::MissionNews::Kind::message && n.text == text && n.script;
    });
}
bool stopped(const sim::MissionStep& step) {
    return std::ranges::count(step.news, sim::MissionNews::Kind::script_stopped, &sim::MissionNews::kind) == 1;
}

}  // namespace

TEST_CASE("campaign script: the file is named in campaign.json and nowhere else", "[campaign][script]") {
    const auto package = opened(scripted("on('turn_end', function() end)"));
    REQUIRE(script_of(*package) != nullptr);
    CHECK(script_mark(*package).size() == 64);
    CHECK(script_of(*opened(test::small_files())) == nullptr);
    CHECK(script_mark(*opened(test::small_files())).empty());

    const auto mistake = [](const PackageFiles& files) {
        const auto none = open_package(files);
        REQUIRE_FALSE(none.has_value());
        CHECK(none.error().front().sentence(true) != none.error().front().sentence(false));
        return sentences_of(none.error());
    };
    CHECK(mistake(test::small_files(with_script())).find("script/main.lua: campaign.json names it") !=
          std::string::npos);
    CHECK(mistake(scripted("", test::with(with_script(), "script/main.lua", "../main.lua")))
              .find("\"script\" must be \"script/main.lua\"") != std::string::npos);
    CHECK(mistake(scripted("", test::with(with_script(), "\"script/main.lua\"", "7"))).find("\"script\"") !=
          std::string::npos);
    // Characters nobody sees, compiled code: named with the line, nothing of it runs.
    CHECK(mistake(scripted("local a = 1\nlocal b = '\xE2\x80\xAE'")).find("script/main.lua, line 2: ") !=
          std::string::npos);
    CHECK_FALSE(open_package(scripted("\x1BLua")).has_value());
    // A file that campaign.json does not name is not used, and said so.
    const auto unused = opened(scripted("on(", test::small_campaign()));
    CHECK(script_of(*unused) == nullptr);
    REQUIRE(unused->warnings.size() >= 1);
    CHECK(sentences_of(unused->warnings).find("it is not used") != std::string::npos);
    CHECK_FALSE(fault_of_files(scripted(std::string(64 * 1024 + 1, ' '))).empty());
    CHECK(fault_of_files(scripted(std::string(64 * 1024, ' '))).empty());
    PackageFiles other = scripted("");
    other.files.emplace_back("script/other.lua", "");
    CHECK_FALSE(fault_of_files(other).empty());
}

TEST_CASE("campaign script: the file goes into a save and back", "[campaign][script][saves]") {
    const PackageFiles files = scripted("-- nothing");
    const auto back = unpack_files(pack_files(files));
    REQUIRE(back.has_value());
    CHECK(back->files == files.files);
    // Another script makes another campaign.
    CHECK(opened(files)->sha256 != opened(scripted("-- nothing!"))->sha256);
}

TEST_CASE("campaign script: the moments of a turn come in their order", "[campaign][script]") {
    Played p(R"lua(
        on("turn_start", function(e)
            if e.turn == 1 then act.add("trust", -5) act.message("hello") return end
            if game.counter("trust") ~= 3 or e.turn ~= 2 or game.turn() ~= 2 then error("start " .. e.turn) end
            act.set_flag("met", true)
        end)
        on("battle_start", function(e)
            if e.turn ~= 1 or e.place ~= "gate" or e.attacker ~= "rival" or e.defender ~= "player" then error("start") end
            if game.map() ~= "first" or game.difficulty() ~= "normal" then error("map") end
        end)
        on("battle_round", function(e)
            if e.round == 2 and e.place == "gate" then act.add("trust", 1) end
        end)
        on("goal_reached", function(e)
            if e.goal ~= "rich" or game.goal_state("rich") ~= "reached" or e.turn ~= 1 then error("goal") end
            act.add("trust", 1)
        end)
        on("turn_end", function(e)
            if e.turn ~= 1 or game.counter("trust") ~= 2 then error("end " .. game.counter("trust")) end
            act.add("trust", 1)
        end))lua");
    const sim::MissionStep first = p.begin();
    CHECK(told(first, "hello"));
    CHECK(p.run.first_texts == std::vector<std::string>{"hello"});
    CHECK(p.state.variables[1] == 0);
    p.game.players.w32(0, kTreasury, 700);  // the goal "rich"
    const sim::MissionStep step = p.turn({3});
    INFO(p.run.state.stop.has_value());
    CHECK_FALSE(stopped(step));
    CHECK(p.state.variables == std::vector<std::int64_t>{1, 3});
    CHECK(p.run.state.turn == 2);
}

TEST_CASE("campaign script: only flags and counters change during a battle", "[campaign][script]") {
    Played p(R"lua(
        on("battle_start", function()
            act.give_money("player", 50)
            act.message("hello")
            act.set_flag("met", true)
            if game.treasury("player") ~= 100 then error("too early") end
        end)
        on("battle_round", function(e)
            if not game.flag("met") or game.treasury("player") ~= 100 then error("round") end
        end)
        on("turn_end", function() if game.treasury("player") ~= 200 then error("end") end end))lua");
    (void)p.begin();
    const sim::MissionStep step = p.turn({2, 1});
    CHECK_FALSE(stopped(step));
    CHECK(p.money() == 200);
    CHECK(std::ranges::count(step.news, std::string{"hello"}, &sim::MissionNews::text) == 2);
    CHECK(step.game_changed);
    CHECK(step.journal.size() == 2);
}

TEST_CASE("campaign script: a fault changes nothing, is told once, and the game goes on", "[campaign][script]") {
    for (const bool in_battle : {false, true}) {
        INFO("in a battle: " << in_battle);
        Played p(std::string(in_battle ? "on('battle_start'" : "on('turn_end'") + R"lua(, function(e)
            act.give_money("player", 1000)
            act.set_flag("met", true)
            if e.turn == 2 then local nothing = nil; nothing.x = 1 end
        end))lua");
        (void)p.begin();
        CHECK_FALSE(stopped(p.turn({1})));
        CHECK(p.money() == 1100);
        const sim::MissionStep fault = p.turn({1, 1, 1});
        CHECK(stopped(fault));
        CHECK(p.money() == 1100);
        CHECK(p.run.end == ScriptEnd::fault);
        REQUIRE(p.run.state.stop.has_value());
        CHECK(p.run.state.stop->turn == 2);
        CHECK(p.run.state.stop->fault == scripting::Fault::error);
        const sim::MissionStep after = p.turn({1});
        CHECK_FALSE(stopped(after));
        CHECK(p.money() == 1100);
        // The campaign itself does what it always did.
        CHECK(p.state.triggers[0].times == 1);
    }
}

TEST_CASE("campaign script: many battles never take the script its end of the turn", "[campaign][script]") {
    Played p(R"lua(
        on("battle_start", function() act.add("trust", 1) end)
        on("battle_round", function() for i = 1, 1000 do game.turn() end end)
        on("turn_end", function() act.set_flag("met", true) end))lua");
    (void)p.begin();
    const std::vector<int> many(200, 1000);
    const sim::MissionStep step = p.turn(many);
    CHECK_FALSE(stopped(step));
    CHECK(p.run.end == ScriptEnd::none);
    CHECK(p.state.variables[0] == 1);
}

TEST_CASE("campaign script: a goal it reaches wins the map, with its own orders", "[campaign][script]") {
    const std::string json =
        test::with(with_script(), "\"hold_turns\": 2, \"until_turn\"",
                   "\"hold_turns\": 2, \"then\": [{ \"do\": \"set_flag\", \"variable\": \"met\", \"value\": true }], "
                   "\"until_turn\"");
    Played p(R"lua(
        on("turn_start", function(e)
            if e.turn == 1 then act.set_flag("met", (act.end_map("won"))) end
        end)
        on("goal_reached", function() error("its own order is told back") end)
        on("turn_end", function(e) if e.turn == 2 then act.end_goal("hold", "reached") end end))lua",
             json);
    (void)p.begin();
    CHECK(p.state.result.empty());  // no map ends before its first turn, and end_map said no
    (void)p.turn();
    CHECK(p.state.result.empty());
    const sim::MissionStep step = p.turn();
    CHECK_FALSE(stopped(step));
    CHECK(p.state.result == "won");
    CHECK(p.state.variables[0] == 1);
    CHECK(p.run.state.turn == 2);  // no turn begins on a map that is over
}

TEST_CASE("campaign script: a goal ended by its own order in a battle is not told back (#2336)", "[campaign][script]") {
    Played p(R"lua(
        on("battle_start", function() act.end_goal("hold", "reached") end)
        on("goal_reached", function() error("its own order is told back") end))lua");
    (void)p.begin();
    const sim::MissionStep step = p.turn({1});
    CHECK_FALSE(stopped(step));
    REQUIRE_FALSE(p.state.goals.empty());
    CHECK(p.state.goals.front().state == sim::GoalState::reached);
}

TEST_CASE("campaign script: end_map only with a result that leads somewhere", "[campaign][script]") {
    Played p(R"lua(
        on("turn_end", function(e)
            if act.end_map("peace") then error("peace") end
            if not act.end_map("lost") then error("lost") end
            if act.set_flag("met", true) then error("behind the end") end
        end))lua");
    (void)p.begin();
    CHECK_FALSE(stopped(p.turn()));
    CHECK(p.state.result == "lost");
}

TEST_CASE("campaign script: end_map takes a result only when a way without a flag leads on (#159, #1778)",
          "[campaign][script]") {
    constexpr std::string_view kLinks = R"("links": [{ "on": "won", "to": "good" }, )";
    constexpr std::string_view kMet = R"({ "when": { "is": "flag", "variable": "met" }, "to": "good" }, )";
    for (const bool sure : {false, true}) {
        CAPTURE(sure);
        const std::string more = std::string{kLinks} + std::string{kMet} + (sure ? R"({ "to": "bad" }, )" : "");
        Played p(R"lua(on("turn_end", function() act.end_map("peace") end))lua",
                 test::with(with_script(), kLinks, more));
        (void)p.begin();
        CHECK_FALSE(stopped(p.turn()));
        CHECK(p.state.result == (sure ? "peace" : ""));
    }
}

TEST_CASE("campaign script: every question is answered, every wrong name ends the script", "[campaign][script]") {
    const std::vector<std::string> right{
        "game.eliminated('third') == true",
        "game.eliminated('player') == false",
        "game.treasury('player') == 1000000000",  // more than a script is told
        "game.treasury('rival') == -50",
        "game.income('player') == 0",
        "game.colonies('player') == 0",
        "game.population('player') == 0",
        "game.systems('player') == 0",
        "game.fleet_strength('player') == 60",
        "game.fleet_strength('rival') == 0",
        "game.owns_star('player', 'gate') == false",
        "game.explored('player', 'gate') == false",
        "game.ships_at('player', 'gate') == 2",
        "game.buildings('player', 7) == 0",
        "game.has_technology('player', 12) == true",
        "game.has_technology('player', 13) == false",
        "game.has_leader('player', 3) == false",
        "game.in_contact('player', 'rival') == true",
        "game.at_war('player', 'rival') == true",
        "game.treaty('player', 'rival') == 'none'",
        "game.treaty('rival', 'player') == 'trade'",
        "game.at_war('player', 'third') == false",  // who is gone has neither war nor treaty
        "game.flag('met') == false",
        "game.counter('trust') == 5",
        "game.goal_state('hold') == 'open'",
    };
    const auto prepare = [](Played& p) {
        p.game.players.w32(0, kTreasury, 2'000'000'000);
        p.game.players.w32(1, kTreasury, static_cast<std::uint32_t>(-50));
        p.game.players.w8(2, kEliminated, 1);
        p.game.players.w8(0, 0x117 + 12, 3);
        p.game.players.w8_of(0, 0x584, 1, 1);
        p.game.players.w8_of(0, 0x627, 1, 4);
        p.game.players.w8_of(1, 0x62F, 0, 1);
        p.game.leaders.w8(3, 0x3A, 0xFF);  // nobody's
        p.game.num_ships = 3;
        for (int s = 0; s < 3; ++s) {
            p.game.ships.w8(s, 0x63, 0);
            p.game.ships.w8(s, 0x64, s == 2 ? 5 : 0);  // the last slot is free
            p.game.ships.w16(s, 0x65, 3);
            p.game.ships.w8(s, 0x10, s);
        }
    };
    std::string all = "on('turn_start', function()\n";
    for (const std::string& question : right) {
        all += "if not (" + question + ") then error([[" + question + "]]) end\n";
    }
    Played p(all + "end)");
    prepare(p);
    const sim::MissionStep step = p.begin();
    CHECK_FALSE(stopped(step));
    // Every question of the list is in here.
    for (const scripting::FunctionInfo& row : scripting::functions()) {
        INFO(row.name);
        CHECK((row.command || row.params.empty() || !row.is_for(scripting::Owner::campaign) ||
               all.find("game." + std::string{row.name} + "(") != std::string::npos));
    }

    for (const char* wrong :
         {"game.treasury('nobody')", "game.owns_star('player', 'nowhere')", "game.flag('trust')", "game.counter('met')",
          "game.flag('none')", "game.goal_state('none')", "game.buildings('player', 900)",
          "game.buildings('player', 0)", "game.has_technology('player', 212)", "game.has_leader('player', 67)",
          "game.at_war('player', 'player')", "game.treasury('+1')"}) {
        INFO(wrong);
        Played q("on('turn_start', function() local x = " + std::string{wrong} + " end)");
        CHECK(stopped(q.begin()));
        CHECK(q.run.end == ScriptEnd::fault);
    }
}

TEST_CASE("campaign script: an order with a wrong name says no and changes nothing", "[campaign][script]") {
    for (const char* wrong : {"act.message('no_text')",
                              "act.show_goal('none')",
                              "act.end_goal('none', 'failed')",
                              "act.set_flag('trust', true)",
                              "act.add('met', 1)",
                              "act.give_money('nobody', 1)",
                              "act.give_money('third', 1)",
                              "act.give_technology('player', 212)",
                              "act.give_leader('player', 67)",
                              "act.give_leader('player', 3)",
                              "act.give_building('player', 'gate', 7)",
                              "act.give_building('player', 'gate', 11)",
                              "act.give_building('player', 'gate', 900)",
                              "act.reveal_star('player', 'nowhere')",
                              "act.set_treaty('player', 'player', 'trade')",
                              "act.set_treaty('player', 'third', 'none')",
                              "act.lock_treaty('player', 'nobody', 5)",
                              "act.declare_war('third', 'player')",
                              "act.change_relation('player', 'player', 5)",
                              "act.end_map('nowhere')"}) {
        INFO(wrong);
        Played p("on('turn_end', function() local ok, why = " + std::string{wrong} +
                 " if ok ~= false or why ~= 'the game refuses it now' then error('taken') end end)");
        p.game.players.w8(2, kEliminated, 1);
        p.game.leaders.w8(3, 0x39, 0);  // serves somebody
        p.game.leaders.w8(3, 0x3A, 1);
        (void)p.begin();
        const std::vector<std::uint8_t> before(p.game.players.bytes().begin(), p.game.players.bytes().end());
        CHECK_FALSE(stopped(p.turn()));
        CHECK(std::ranges::equal(before, p.game.players.bytes()));
    }
}

TEST_CASE("campaign script: its state is saved and comes back, another version ends it", "[campaign][script][saves]") {
    Played p(
        "on('turn_start', function() act.message('hello') end) on('turn_end', function(e) if e.turn == 2 then "
        "error('x') end end)");
    (void)p.begin();
    (void)p.turn();
    REQUIRE(p.run.state.instructions > 0);
    const std::vector<std::string> lines = script_lines(p.run);
    CHECK(lines.size() == 2);
    CHECK(parse_mission(lines).has_value());  // other readers pass over them
    CHECK(parse_script(lines, *p.package) == p.run);
    (void)p.turn();
    REQUIRE(p.run.end == ScriptEnd::fault);
    CHECK(parse_script(script_lines(p.run), *p.package) == p.run);

    // Other prices, another text: the script ends, and the player is told once.
    std::vector<std::string> older = lines;
    older[0] = test::with(older[0], " " + std::to_string(kScriptRules) + " runs", " 999 runs");
    const ScriptRun other = parse_script(older, *p.package);
    CHECK(other.end == ScriptEnd::other_program);
    CHECK(other.ended_now);
    CHECK_FALSE(other.runs());
    const ScriptRun later = parse_script(script_lines(other), *p.package);
    CHECK(later.end == ScriptEnd::other_program);
    CHECK_FALSE(later.ended_now);
    CHECK(parse_script(lines, *opened(scripted("-- another one"))).end == ScriptEnd::other_program);
    // A save whose campaign has a script but no line of it: the same.
    CHECK(parse_script({}, *p.package).end == ScriptEnd::other_program);

    // None of a campaign without one.
    CHECK(script_lines(ScriptRun{}).empty());
    const auto plain = opened(test::small_files());
    CHECK(parse_script({}, *plain) == ScriptRun{});
    CHECK(parse_script(lines, *plain).end == ScriptEnd::other_program);
}

TEST_CASE("campaign script: damaged lines of a script never keep a game from being loaded",
          "[campaign][script][saves]") {
    const auto package = opened(scripted("on('turn_end', function() act.set_flag('met', true) end)"));
    const std::string good = "script " + script_mark(*package) + " " + std::to_string(kScriptRules) + " runs 1 0 0 0";
    REQUIRE(parse_script(std::vector<std::string>{good}, *package).runs());
    for (const std::vector<std::string>& bad :
         std::vector<std::vector<std::string>>{{"script"},
                                               {"script x 1 runs 0 0 0 0"},
                                               {test::with(good, "runs 1", "runs -1")},
                                               {test::with(good, "runs", "sleeps")},
                                               {"script_stop error turn_end 1"},
                                               {"script_text hello"},
                                               {"scripted"},
                                               {good, good},
                                               {good, "script_stop none turn_end 1"},
                                               {good, "script_text HELLO!"},
                                               {good, "script_text not.in.the.texts"},
                                               {good, "script_text " + std::string(500, 'a')}}) {
        INFO(bad.front());
        const ScriptRun run = parse_script(bad, *package);
        CHECK(run.gone());
        CHECK(run.ended_now);
        // Written again it is in order, and nothing is told a second time.
        const ScriptRun again = parse_script(script_lines(run), *package);
        CHECK(again.gone());
        CHECK_FALSE(again.ended_now);
    }
    // A text of the campaign is in order.
    const ScriptRun told = parse_script(std::vector<std::string>{good, "script_text hello"}, *package);
    CHECK(told.runs());
    CHECK(told.first_texts == std::vector<std::string>{"hello"});
    // A date before the start of a game, as only a changed save has it: what is written can be read.
    Played p("on('turn_end', function() end)");
    p.game.stardate = 34'000;
    (void)p.turn();
    CHECK(p.run.state.turn < 0);
    CHECK_FALSE(parse_script(script_lines(p.run), *p.package).ended_now);
}

TEST_CASE("campaign script: a text that does not run in the middle of a map ends the script, not the game",
          "[campaign][script][saves]") {
    for (const char* text : {"error('x')", "on('turn_end', function(", "while true do end", "on('turn_end', 5)",
                             "local t = {} for i = 1, 1e9 do t[i] = {i} end"}) {
        INFO(text);
        Played p(text);
        p.run.state.turn = 1;  // a save says that it runs
        const sim::MissionStep first = p.turn();
        CHECK(stopped(first));
        CHECK(p.run.end == ScriptEnd::fault);
        REQUIRE(p.run.state.stop.has_value());
        CHECK(p.run.state.stop->fault != scripting::Fault::machine);
        p.run = parse_script(script_lines(p.run), *p.package);
        CHECK(p.run.end == ScriptEnd::fault);
        CHECK_FALSE(stopped(p.turn()));  // told once, and quiet from then on
        (void)p.turn();
        CHECK(p.state.triggers[0].times == 1);  // the campaign goes on
    }
}

TEST_CASE("campaign script: an order that fails ends the script from every moment, want of memory only the turn",
          "[campaign][script]") {
    for (const char* moment : {"battle_start", "battle_round", "turn_end"}) {
        for (const bool memory : {false, true}) {
            INFO(moment << ", no memory: " << memory);
            Played p("on('" + std::string{moment} + "', function() act.give_money('player', 5) end)");
            (void)p.begin();
            ScriptedMap map = p.map();
            map.carry_out = [memory](sim::TurnState&, sim::MissionState&, const sim::CampaignOrder&,
                                     sim::MissionStep&) -> std::string {
                if (memory) {
                    throw std::bad_alloc();
                }
                throw std::runtime_error("the game failed");
            };
            MapScript script(map, p.state, p.run);
            const sim::BattleFight fight{.attacker = 1, .defender = 0, .star = 3};
            script.battle_begins(p.game, fight);
            script.battle_fought(p.game, fight, 2);
            ++p.game.stardate;
            sim::MissionStep step;
            CHECK_NOTHROW(step = script.end_turn(p.game, sim::UsualEnd::none, nullptr));
            CHECK(script.machine_fault().empty() == !memory);
            CHECK(stopped(step) == !memory);
            CHECK((p.run.end == ScriptEnd::fault) == !memory);
            CHECK(p.money() == 100);
        }
    }
}

TEST_CASE("campaign script: every turn starts from the saved values alone", "[campaign][script][saves]") {
    const std::string script = R"lua(
        local seen = 0
        on("turn_start", function() seen = seen + 1 act.add("trust", seen) end)
        on("turn_end", function(e)
            seen = seen + 1
            if seen ~= 1 then error("a value lived on") end
            for i = 1, 3 do act.message("hello") end
            act.give_money("player", e.turn)
        end))lua";
    Played whole(script), pieces(script);
    (void)whole.begin();
    (void)pieces.begin();
    for (int turn = 1; turn <= 6; ++turn) {
        // Saved and loaded, and the turn is run once and dropped before it counts.
        const auto run = parse_script(script_lines(pieces.run), *pieces.package);
        const auto state = parse_mission(mission_lines(pieces.state));
        REQUIRE(state.has_value());
        const sim::TurnState game = pieces.game;
        (void)pieces.turn({2});
        pieces.game = game;
        pieces.run = run;
        pieces.state = *state;
        const sim::MissionStep a = whole.turn({2}), b = pieces.turn({2});
        CHECK(a.news == b.news);
        CHECK(whole.state == pieces.state);
        CHECK(whole.run == pieces.run);
        CHECK(whole.money() == pieces.money());
    }
    CHECK(whole.money() == 121);
}

TEST_CASE("campaign script: Classic runs none", "[campaign][script]") {
    Played p("on('turn_start', function() act.set_flag('met', true) end)");
    ScriptedMap map = p.map();
    map.mode = GameMode::classic;
    MapScript script(map, p.state, p.run);
    CHECK_FALSE(script.start_fault().empty());
    (void)script.begin(p.game, nullptr);
    CHECK(p.state.variables[0] == 0);
}

TEST_CASE("campaign script: a script that cannot start names its line", "[campaign][script]") {
    Played p("local a = 1\nlocal b = = 2");
    const MapScript script(p.map(), p.state, p.run);
    INFO(script.start_fault());
    CHECK(script.start_fault().starts_with("script/main.lua, line 2: "));
}

TEST_CASE("campaign script: with a script the ways to win are no longer counted", "[campaign][script]") {
    const std::string json = test::with(with_script(), "\"need\": \"required\"", "\"need\": \"optional\"");
    CHECK(open_package(scripted("", json)).has_value());
    CHECK_FALSE(
        open_package(test::small_files(test::with(json, "\"script\": \"script/main.lua\",\n", ""))).has_value());
}

TEST_CASE("campaign script: the trial of the tools finds wrong names and faults with their line",
          "[campaign][script]") {
    const auto tried = [](const std::string& script) { return try_script(*opened(scripted(script))); };
    const ScriptReport good = tried("on('turn_end', function() if game.flag('met') then act.message('hello') end end)");
    CHECK(good.problems.empty());
    CHECK(good.events == std::vector<std::string>{"turn_end"});
    CHECK(good.trials == 6);

    const ScriptReport names = tried(R"(-- one
on("turn_end", function()
    act.message("helo")
    act.show_goal("hold")
    if game.flag("met") then act.set_flag("mett", true) end
end)
on("turn_start", function() local x = game.treasury("player") + game.treasury("nobody") end)
on("battle_start", function() undefined() end)
on("battle_round", function(e) if game.at_war("player", "rival") then e.nothing.x = 1 end end))");
    const std::string all = sentences_of(names.problems);
    INFO(all);
    CHECK(names.problems.size() == 5);
    CHECK(all.find("script/main.lua, line 3, station first: there is no text helo in text/en.json") !=
          std::string::npos);
    CHECK(all.find("line 5, station first: the campaign has no variable mett") != std::string::npos);
    CHECK(all.find("line 7, station first: there is no empire nobody on the map first") != std::string::npos);
    CHECK(all.find("line 8, station first: ") != std::string::npos);
    CHECK(sentences_of(names.problems, true)
              .find("Zeile 7, Station first: auf der Karte first gibt es kein Reich "
                    "nobody") != std::string::npos);
    // Only with some answers: a warning, because it may never happen.
    CHECK(std::ranges::count(names.problems, true, &Problem::warning) == 1);

    const ScriptReport broken = tried("on('turn_end', function()\nend");
    REQUIRE(broken.problems.size() == 1);
    CHECK(broken.problems[0].line == 2);
    CHECK(try_script(*opened(test::small_files())).problems.empty());
}

TEST_CASE("campaign script: the example can be played and has no mistake", "[campaign][script]") {
    const auto files =
        read_folder(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "docs/design/campaign-format/the-ledger");
    REQUIRE(files.has_value());
    REQUIRE(files->find("script/main.lua") != nullptr);
    CHECK(files->find("script/main.lua")->find('\r') == std::string::npos);  // its check number is the same everywhere
    const auto package = opened(*files);
    CHECK(sentences_of(package->warnings).empty());
    const ScriptReport report = try_script(*package);
    INFO(sentences_of(report.problems));
    CHECK(report.problems.empty());
    CHECK(report.events.size() == 3);

    // Without anything else in the game: paid a tenth at a time, then three notes.
    const Station* loan = package->campaign.station("loan");
    const sim::Mission mission = make_mission(package->campaign, loan->map, Level::normal);
    sim::MissionState state = start_map(start_run(*package, Level::normal, 1), mission);
    ScriptRun run{.mark = script_mark(*package)};
    const ScriptedMap map{.package = *package, .station = *loan, .mission = mission, .level = Level::normal};
    sim::TurnState game;
    game.num_players = 2;
    game.num_stars = 10;
    (void)MapScript(map, state, run).begin(game, nullptr);
    CHECK(game.players.u32(0, kTreasury) == 200);
    for (int turn = 1; turn <= 40; ++turn) {
        if (turn == 11) {
            CHECK(game.players.u32(0, kTreasury) == 180);
            CHECK(state.variables[0] == 180);
            game.players.w32(0, kTreasury, 0);
        }
        ++game.stardate;
        (void)MapScript(map, state, run).end_turn(game, sim::UsualEnd::none, nullptr);
    }
    CHECK(run.end == ScriptEnd::none);
    CHECK(state.variables[1] == 3);
    CHECK(state.result == "lost");
}

TEST_CASE("campaign script: the trial is as strict as the game about what a call may calculate", "[campaign][script]") {
    // One piece of work with a price far above the limit of a call.
    const auto package = opened(scripted("on('turn_end', function()\n  table.create(2^31 - 1, 2^31 - 1)\nend)"));
    const ScriptReport report = try_script(*package);
    INFO(sentences_of(report.problems));
    CHECK(report.trials == 6);
    REQUIRE(report.problems.size() == 1);
    CHECK_FALSE(report.problems[0].warning);
    CHECK(report.problems[0].text.find("more than 2000000 instructions") != std::string::npos);
    CHECK(report.instructions <= scripting::Limits{}.instructions);
    CHECK_FALSE(report.cut_short);

    // A trial that ends early says so, with everything it has found until then.
    std::string many;
    for (int n = 0; n < 40; ++n) {
        many += (n == 0 ? "" : ",\n");
        many += test::with(
            R"({ "id": "map0", "kind": "map", "title": "first.title", "galaxy": { "source": "generated", "seed": 7, "size": 0 },
"empires": [{ "id": "rival", "control": "computer" }, { "id": "player", "control": "human" }],
"goals": [{ "id": "wait", "need": "required", "points": 10, "when": { "is": "turn_reached", "turn": 9 } }], "links": [{ "on": "won", "to": "next" }] })",
            "map0", "map" + std::to_string(n));
        many = test::with(many, "\"next\"", n == 39 ? "\"good\"" : "\"map" + std::to_string(n + 1) + "\"");
    }
    std::string json = with_script();
    const std::size_t from = json.find("{ \"id\": \"first\""), to = json.find("{ \"id\": \"good\"");
    json = json.substr(0, from) + many + ",\n" + json.substr(to);
    json = test::with(json, "\"start\": \"first\"", "\"start\": \"map0\"");
    const ScriptReport cut = try_script(*opened(scripted("on('turn_end', function() while true do end end)", json)));
    CHECK(cut.cut_short);
    CHECK_FALSE(cut.problems.empty());
    CHECK(cut.trials < 240);
}

TEST_CASE("campaign script: the trial runs the turns the script names (#1958)", "[campaign][script]") {
    const ScriptReport report = try_script(
        *opened(scripted("on('turn_end', function(event) if event.turn == 5 then act.message('helo') end end)")));
    INFO(sentences_of(report.problems));
    REQUIRE(report.problems.size() == 1);
    CHECK(report.problems[0].text.find("there is no text helo") != std::string::npos);
}

TEST_CASE("campaign script: the trial tells a battle without a place or a side, and every goal (#1958)",
          "[campaign][script]") {
    const auto tried = [](const std::string& script) { return try_script(*opened(scripted(script))); };
    const ScriptReport bare =
        tried("on('battle_start', function(e)\n  if game.owns_star('player', e.place) then end\nend)");
    INFO(sentences_of(bare.problems));
    REQUIRE(bare.problems.size() == 1);
    CHECK(bare.problems[0].warning);
    CHECK(bare.problems[0].line == 2);
    CHECK(tried("on('battle_start', function(e) if e.place and game.owns_star('player', e.place) then end end)")
              .problems.empty());
    const ScriptReport goals =
        tried("on('goal_reached', function(e)\n  if e.goal == 'rich' then act.message('helo') end\nend)");
    CHECK(goals.problems.size() == 1);
}

TEST_CASE("campaign script: the first script of the pages passes the check and says a missing text (#1958)",
          "[campaign][script][authors]") {
    const std::filesystem::path docs = std::filesystem::path{OPENMOO2_SOURCE_DIR} / "docs";
    for (const char* name : {"scripts.md", "scripts.de.md"}) {
        INFO(name);
        std::ifstream in(docs / "modding" / name, std::ios::binary);
        std::string page{std::istreambuf_iterator<char>(in), {}};
        std::erase(page, '\r');
        const std::size_t from = page.find("```lua\n");
        REQUIRE(from != std::string::npos);
        const std::string script = page.substr(from + 7, page.find("\n```", from) - from - 7);
        auto files = read_folder(docs / "design" / "campaign-format" / "two-roads");
        REQUIRE(files);
        for (auto& [file, text] : files->files) {
            if (file == "campaign.json") {
                text = test::with(text, "\"start\"", "\"script\": \"script/main.lua\",\n  \"start\"");
            }
        }
        files->files.emplace_back("script/main.lua", script);
        std::ranges::sort(files->files);
        const ScriptReport report = try_script(*opened(*files));
        const std::string all = sentences_of(report.problems);
        INFO(all);
        REQUIRE_FALSE(report.problems.empty());
        for (const Problem& p : report.problems) {
            CHECK(p.text.find("there is no text story.help") != std::string::npos);
        }
    }
}

TEST_CASE("campaign script: the turns on a line with a turn are tried first, and left out numbers are said (#1958)",
          "[campaign][script]") {
    // Years and presents stand before the turns: they must not take their places.
    const std::string late =
        "-- 1996, 1830, 1831, 1832, 1833, 1834, 1835, 1836, 1837\n"
        "local gifts = { 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31, 33 }\n"
        "on('turn_end', function(e)\n"
        "  if e.turn == 5 or e.turn == 12 or e.turn == 40 or e.turn == 55 or e.turn == 90 then\n"
        "    if e.turn == 90 then act.message('helo') end\n"
        "  end\nend)";
    const ScriptReport report = try_script(*opened(scripted(late)));
    INFO(sentences_of(report.problems));
    CHECK(report.problems.size() == 1);
    CHECK(report.turns_left_out);
    CHECK_FALSE(
        try_script(*opened(scripted("on('turn_end', function(e) if e.turn == 9 then end end) -- 1 2 3 4 5 6 7 8")))
            .turns_left_out);
}

TEST_CASE("campaign script: a map that the script ends on another one only is told (#1961)", "[campaign][script]") {
    const std::string two = test::with(
        test::with(with_script(), "\"need\": \"required\"", "\"need\": \"optional\""),
        "{ \"id\": \"good\", \"kind\": \"ending\"",
        R"({ "id": "second", "kind": "map", "title": "first.title", "galaxy": { "source": "generated", "seed": 7, "size": 0 },
"empires": [{ "id": "rival", "control": "computer" }, { "id": "player", "control": "human" }],
"goals": [{ "id": "wait", "need": "optional", "points": 10, "when": { "is": "turn_reached", "turn": 9 } }],
"links": [{ "on": "won", "to": "good" }] },
{ "id": "good", "kind": "ending")");
    const std::string json = test::with(two, "{ \"on\": \"won\", \"to\": \"good\" }, { \"on\": \"lost\"",
                                        "{ \"on\": \"won\", \"to\": \"second\" }, { \"on\": \"lost\"");
    const auto tried = [&](const std::string& script) { return try_script(*opened(scripted(script, json))); };
    const ScriptReport one =
        tried("on('turn_end', function() if game.map() == 'first' then act.end_map('won') end end)");
    INFO(sentences_of(one.problems));
    REQUIRE(one.problems.size() == 1);
    CHECK(one.problems[0].warning);
    CHECK(one.problems[0].station == "second");
    CHECK(tried("on('turn_end', function() act.end_map('won') end)").problems.empty());
}

// The count stands in every save and decides where a script ends. What the list of functions gets for mods (#2801) must
// not make a campaign's script dearer: 11,356 is what the program needed before.
TEST_CASE("campaign script: what a script needs does not change by what mods get", "[campaign][script]") {
    const auto files =
        read_folder(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "docs" / "design" / "campaign-format" / "the-ledger");
    REQUIRE(files.has_value());
    const ScriptReport report = try_script(*opened(*files));
    CHECK(report.problems.empty());
    CHECK(report.trials == 96);
    CHECK(report.instructions == 11'356);
}
