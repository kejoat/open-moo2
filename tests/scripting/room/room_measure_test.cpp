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
#include "hidden_work.hpp"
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

// The best of three: other programs run on the PC too.
template <class Work>
double best_seconds_of(const Work& work) {
    return std::min({seconds_of(work), seconds_of(work), seconds_of(work)});
}

using Times = std::vector<std::pair<double, std::string>>;

void print_slowest(const char* title, Times& times, std::size_t most) {
    std::ranges::sort(times, std::greater{});
    std::printf("%s\n", title);
    for (std::size_t i = 0; i < std::min(times.size(), most); ++i) {
        std::printf("%8.1f ms  %s\n", times[i].first * 1000, times[i].second.c_str());
    }
}

// Every piece of hidden work, one list after the other.
template <class Use>
void for_hidden_work(const Use& use) {
    for (const std::span<const scripting::test::HiddenWork> list :
         {std::span<const scripting::test::HiddenWork>(scripting::test::kHiddenInTables),
          std::span<const scripting::test::HiddenWork>(scripting::test::kHiddenInErrors),
          std::span<const scripting::test::HiddenWork>(scripting::test::kHiddenInValues)}) {
        for (const scripting::test::HiddenWork& work : list) {
            use(work);
        }
    }
}

}  // namespace

TEST_CASE("script room: how long the attacks take", "[.][measure]") {
    const auto engine = make_lua_engine();
    Times times;
    const auto measure = [&](std::string name, const std::string& script) {
        EngineResult result;
        const double seconds = best_seconds_of([&] { result = engine->load(script, Limits{}); });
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
    for_hidden_work([&](const scripting::test::HiddenWork& work) {
        measure("hidden: " + std::string(work.name), scripting::test::with_rounds(work, 100'000'000));
    });
    print_slowest("slowest events:", times, 20);
    std::size_t reserved = 0;
    const std::size_t used = openmoo2::test::stack_used(&reserved);
    std::printf("deepest stack of the program: %zu of %zu bytes\n", used, reserved);
}

// Scripts that stay just below the limit of an event, and texts that are hard to compile, called until the limit of the
// turn stops them.
TEST_CASE("script room: how long the worst turns take", "[.][measure]") {
    const auto engine = make_lua_engine();
    Times times;
    const auto measure = [&](std::string name, const std::string& script) {
        int events = 0;
        bool started = true;
        const double seconds = best_seconds_of([&] {
            FakeCampaign campaign;
            ScriptHost host;
            started = host.start(GameMode::remake, script, *engine).empty();
            for (events = 0; started && !host.state().stop && events < 1000; ++events) {
                host.notify({.event = Event::turn_end, .turn = 1}, campaign);
            }
        });
        times.emplace_back(seconds,
                           std::move(name) + (started ? ", events " + std::to_string(events) : ", not started"));
    };
    for_hidden_work([&](const scripting::test::HiddenWork& work) {
        const auto script = [&work](std::uint64_t rounds) {
            return "on('turn_end', function() " + scripting::test::with_rounds(work, rounds) + " end)";
        };
        const auto used = [&](std::uint64_t rounds) {
            FakeCampaign campaign;
            ApiSession session(campaign);
            return engine->run(script(rounds), {.event = Event::turn_end, .turn = 1}, session, Limits{}).instructions;
        };
        const std::uint64_t none = used(0);
        const double price = static_cast<double>(used(100) - none) / 100;
        measure(std::string(work.name),
                script(static_cast<std::uint64_t>((1'900'000 - static_cast<double>(none)) / std::max(price, 1.0))));
    });
    for (const auto& [name, attack] : scripting::test::compile_attacks()) {
        measure("compile: " + name, std::string(scripting::test::kEmptyHandler) + attack);
    }
    measure("many small events", std::string(scripting::test::kEmptyHandler));
    print_slowest("slowest turns:", times, 15);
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
