// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The script of a campaign (#159) without a program around it: its file, its lines in a save, the moments and orders on
// a made-up game, and the trial of the tools.
#include "openmoo2/campaign/script.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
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
        const auto package = open_package(files);
        REQUIRE_FALSE(package.has_value());
        CHECK(package.error().front().sentence(true) != package.error().front().sentence(false));
        return sentences_of(package.error());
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
        CHECK((row.command || row.params.empty() ||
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
    const auto back = parse_script(lines, *p.package);
    REQUIRE(back.has_value());
    CHECK(*back == p.run);
    (void)p.turn();
    REQUIRE(p.run.end == ScriptEnd::fault);
    const auto stop = parse_script(script_lines(p.run), *p.package);
    REQUIRE(stop.has_value());
    CHECK(*stop == p.run);

    // Other prices, another text: the script ends, and the player is told once.
    std::vector<std::string> older = lines;
    older[0] = test::with(older[0], " " + std::to_string(kScriptRules) + " runs", " 999 runs");
    const auto other = parse_script(older, *p.package);
    REQUIRE(other.has_value());
    CHECK(other->end == ScriptEnd::other_program);
    CHECK(other->ended_now);
    CHECK_FALSE(other->runs());
    const auto later = parse_script(script_lines(*other), *p.package);
    REQUIRE(later.has_value());
    CHECK(later->end == ScriptEnd::other_program);
    CHECK_FALSE(later->ended_now);
    const auto text = parse_script(lines, *opened(scripted("-- another one")));
    REQUIRE(text.has_value());
    CHECK(text->end == ScriptEnd::other_program);
    // A save whose campaign has a script but no line of it: the same.
    const auto missing = parse_script({}, *p.package);
    REQUIRE(missing.has_value());
    CHECK(missing->end == ScriptEnd::other_program);

    // None of a campaign without one, and damage is named.
    CHECK(script_lines(ScriptRun{}).empty());
    const auto plain = opened(test::small_files());
    CHECK(parse_script({}, *plain).has_value());
    CHECK_FALSE(parse_script(lines, *plain).has_value());
    for (const std::string& bad :
         {std::string{"script"}, std::string{"script x 1 runs 0 0 0 0"}, "script " + p.run.mark + " 1 runs -1 0 0 0",
          "script " + p.run.mark + " 1 sleeps 1 0 0 0", std::string{"script_stop error turn_end 1"},
          std::string{"script_text hello"}, std::string{"scripted"}}) {
        INFO(bad);
        CHECK_FALSE(parse_script(std::vector<std::string>{bad}, *p.package).has_value());
    }
    CHECK_FALSE(parse_script(std::vector<std::string>{lines[0], lines[0]}, *p.package).has_value());
    CHECK_FALSE(
        parse_script(std::vector<std::string>{lines[0], "script_stop none turn_end 1"}, *p.package).has_value());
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
        REQUIRE(run.has_value());
        REQUIRE(state.has_value());
        const sim::TurnState game = pieces.game;
        (void)pieces.turn({2});
        pieces.game = game;
        pieces.run = *run;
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
