// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every attack of attack_scripts.hpp against the real room, through the same engine that the game uses.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <chrono>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "../../stack_depth.hpp"
#include "../attack_scripts.hpp"
#include "../fake_campaign.hpp"
#include "compile_attacks.hpp"
#include "openmoo2/scripting/lua_engine.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2;
using namespace openmoo2::scripting;
using openmoo2::scripting::test::Attack;
using openmoo2::scripting::test::End;
using openmoo2::scripting::test::FakeCampaign;

namespace {

bool ended_as_expected(End end, Fault fault) {
    switch (end) {
        case End::error:
            return fault == Fault::error;
        case End::instructions:
            return fault == Fault::instructions;
        case End::memory:
            return fault == Fault::memory;
        case End::stopped:
            return fault != Fault::none;
        case End::harmless:
            return fault == Fault::none;
    }
    return false;
}

void check_attacks(std::span<const Attack> attacks) {
    const auto engine = make_lua_engine();
    for (const Attack& attack : attacks) {
        std::string script(attack.script);
        if (script == "NESTED") {
            script = "local x = " + std::string(200, '(') + "1" + std::string(200, ')');
        }
        if (script == "LONGNUMBER") {
            script = "local x = 0." + std::string(600, '3');
        }
        const auto begin = std::chrono::steady_clock::now();
        const EngineResult result = engine->load(script, Limits{});
        const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - begin;
        INFO(attack.name << ": " << to_string(result.fault) << ", " << result.message << ", " << result.instructions
                         << " instructions, " << seconds.count() << " s");
        CHECK(ended_as_expected(attack.end, result.fault));
        if (!attack.message.empty()) {
            CHECK_THAT(result.message, ContainsSubstring(std::string(attack.message)));
        }
        CHECK(result.message.size() < 700);
        CHECK(result.message.find('\n') == std::string::npos);
        CHECK(seconds.count() < 20.0);  // debug builds with sanitizers; a program for players needs far below 1 s
    }
}

EngineResult run_event(ScriptEngine& engine, FakeCampaign& campaign, std::string_view text,
                       std::vector<Command>* commands = nullptr) {
    ApiSession session(campaign);
    EngineResult result = engine.run(text, {.event = Event::turn_end, .turn = 7}, session, Limits{});
    if (commands != nullptr) {
        *commands = session.commands();
    }
    return result;
}

}  // namespace

TEST_CASE("script room: no way out", "[scripting][room][security]") {
    check_attacks(scripting::test::kEscapes);
}

TEST_CASE("script room: endless work ends", "[scripting][room][security]") {
    check_attacks(scripting::test::kEndlessWork);
}

TEST_CASE("script room: memory and depth are limited", "[scripting][room][security]") {
    check_attacks(scripting::test::kSpaceAndDepth);
    std::size_t reserved = 0;
    const std::size_t used = openmoo2::test::stack_used(&reserved);
    INFO("stack " << used << " of " << reserved);
    CHECK((reserved == 0 || used < reserved / 4 * 3));
}

TEST_CASE("script room: texts that are hard to compile end soon", "[scripting][room][security]") {
    const auto engine = make_lua_engine();
    for (const auto& [name, script] : scripting::test::compile_attacks()) {
        REQUIRE(script.size() <= kMaxScriptBytes);
        const auto begin = std::chrono::steady_clock::now();
        const EngineResult result = engine->load(script, Limits{});
        const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - begin;
        INFO(name << ": " << to_string(result.fault) << ", " << result.message << ", " << seconds.count() << " s");
        CHECK(seconds.count() < 20.0);
        CHECK(result.message.size() < 700);
    }
}

TEST_CASE("script room: broken texts and patterns are errors", "[scripting][room][security]") {
    check_attacks(scripting::test::kBrokenText);
}

TEST_CASE("script room: nothing that differs between PCs", "[scripting][room][security]") {
    check_attacks(scripting::test::kOtherResults);
}

TEST_CASE("script room: compiled code is refused", "[scripting][room][security]") {
    const auto engine = make_lua_engine();
    const EngineResult result = engine->load("\x1bLua\x55", Limits{});
    CHECK(result.fault == Fault::error);
    CHECK_THAT(result.message, ContainsSubstring("binary chunk"));
}

TEST_CASE("script room: attacks on the functions of the game", "[scripting][room][security]") {
    const auto engine = make_lua_engine();
    FakeCampaign campaign;
    for (const char* body : {
             "act.give_money('player', 1.5)",
             "act.give_money('player', 0/0)",
             "act.give_money('player', 2^40)",
             "act.give_money('player', '50')",
             "act.give_money({}, 50)",
             "act.give_money('player')",
             "act.message(string.rep('a', 60000))",
             "act.message('../../x')",
             "act.message('a\\nb')",
             "game.treasury('nobody')",
             "game.treasury(print)",
             "game.treasury(table.unpack({}, 1, 100))",
             "for i = 1, 65 do act.set_flag('a', true) end",
             "while true do pcall(game.turn) end",
             "on('turn_end', print)",
         }) {
        std::vector<Command> commands;
        const EngineResult result =
            run_event(*engine, campaign, std::string("on('turn_end', function(e) ") + body + " end)");
        INFO(body << " -> " << result.message);
        CHECK(result.fault != Fault::none);
        CHECK(result.message.find('\n') == std::string::npos);
    }
}

TEST_CASE("script room: an event asks, orders and forgets", "[scripting][room]") {
    const auto engine = make_lua_engine();
    FakeCampaign campaign;
    std::vector<Command> commands;
    const std::string text = R"lua(
        calls = 0
        on('turn_end', function(e)
            calls = calls + 1
            assert(calls == 1)  -- no value lives on to the next event
            assert(e.turn == 7 and e.goal == nil and API_VERSION == 1)
            if game.treasury('player') < 200 then
                assert(act.give_money('player', 50 // 1) == true)
            end
        end))lua";
    CHECK(engine->load(text, Limits{}).events == 1U << static_cast<unsigned>(Event::turn_end));
    for (int i = 0; i < 2; ++i) {
        const EngineResult result = run_event(*engine, campaign, text, &commands);
        INFO(result.message);
        REQUIRE(result.fault == Fault::none);
        REQUIRE(commands.size() == 1);
        CHECK(commands[0] == Command{Function::give_money, {Value{std::string("player")}, Value{std::int64_t{50}}}});
    }
    campaign.refuse = "not now";
    const EngineResult refused = run_event(*engine, campaign, R"lua(on('turn_end', function()
        local ok, why = act.set_flag('a', true) assert(ok == false and why == 'the game refuses it now') end))lua",
                                           &commands);
    INFO(refused.message);
    CHECK(refused.fault == Fault::none);
    CHECK(commands.empty());
}

TEST_CASE("script room: on() takes known events, once each", "[scripting][room]") {
    const auto engine = make_lua_engine();
    CHECK(engine->load("on('nothing', print)", Limits{}).fault == Fault::error);
    CHECK(engine->load("on('turn_end', print) on('turn_end', print)", Limits{}).fault == Fault::error);
    CHECK(engine->load("on('turn_end', 5)", Limits{}).fault == Fault::error);
    CHECK(engine
              ->load("for _, n in ipairs{'turn_start', 'turn_end', 'battle_start', 'battle_round', 'goal_reached'} "
                     "do on(n, print) end",
                     Limits{})
              .events == 31);
}
