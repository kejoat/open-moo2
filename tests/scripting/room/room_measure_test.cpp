// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Measures the limits (hidden, only on request: openmoo2_tests "[measure]"): time of the attacks, of an ordinary event
// and of an event without a script. The numbers in docs/design/scripting.md come from here.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdio>
#include <initializer_list>
#include <span>
#include <string>
#include <vector>

#include "../../stack_depth.hpp"
#include "../attack_scripts.hpp"
#include "../fake_campaign.hpp"
#include "compile_attacks.hpp"
#include "openmoo2/scripting/lua_engine.hpp"

using namespace openmoo2;
using namespace openmoo2::scripting;
using openmoo2::scripting::test::Attack;
using openmoo2::scripting::test::FakeCampaign;

namespace {

template <class Work>
double seconds_of(const Work& work) {
    const auto begin = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
}

}  // namespace

TEST_CASE("script room: how long the attacks take", "[.][measure]") {
    const auto engine = make_lua_engine();
    std::vector<std::pair<double, std::string>> times;
    const auto measure = [&](std::string name, const std::string& script) {
        EngineResult result;
        const double seconds = seconds_of([&] { result = engine->load(script, Limits{}); });
        times.emplace_back(seconds, std::move(name) + " (" + std::to_string(result.instructions) + ")");
    };
    for (const std::span<const Attack> list :
         {std::span<const Attack>(scripting::test::kEscapes), std::span<const Attack>(scripting::test::kEndlessWork),
          std::span<const Attack>(scripting::test::kSpaceAndDepth),
          std::span<const Attack>(scripting::test::kBrokenText),
          std::span<const Attack>(scripting::test::kOtherResults)}) {
        for (const Attack& attack : list) {
            measure(std::string(attack.name), std::string(attack.script));
        }
    }
    for (const auto& [name, script] : scripting::test::compile_attacks()) {
        measure("compile: " + name, script);
    }
    std::ranges::sort(times, std::greater{});
    for (std::size_t i = 0; i < std::min<std::size_t>(times.size(), 20); ++i) {
        std::printf("%8.1f ms  %s\n", times[i].first * 1000, times[i].second.c_str());
    }
    std::size_t reserved = 0;
    const std::size_t used = openmoo2::test::stack_used(&reserved);
    std::printf("deepest stack of the program: %zu of %zu bytes\n", used, reserved);
}

TEST_CASE("script room: what an event costs", "[.][measure]") {
    const auto engine = make_lua_engine();
    FakeCampaign campaign;
    ScriptHost host;
    const std::string script = R"lua(
        on("turn_end", function(event)
          if event.turn >= 20 and game.treasury("player") < 200 then
            act.give_money("player", 250) act.message("story.help") act.set_flag("help_sent", true)
          end
        end))lua";
    REQUIRE(host.start(GameMode::remake, script, *engine).empty());
    constexpr int kEvents = 2000;
    const double with = seconds_of([&] {
        for (int i = 0; i < kEvents; ++i) {
            host.notify({.event = Event::turn_end, .turn = 20 + i}, campaign);
        }
    });
    REQUIRE_FALSE(host.state().stop);
    std::printf("one event of a small script: %.3f ms, %llu instructions with the cost of the event\n",
                with * 1000 / kEvents, static_cast<unsigned long long>(host.state().instructions));

    constexpr int kEmpty = 100'000'000;
    ScriptHost none;
    const EventInfo event{.event = Event::battle_round, .turn = 1};
    const double without = seconds_of([&] {
        for (int i = 0; i < kEmpty; ++i) {
            none.notify(event, campaign);
        }
    });
    std::printf("one event without a script: %.3f ns\n", without * 1e9 / kEmpty);
}
