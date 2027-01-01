// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How long the orders of mods (#2847) take in the largest game, by hand: openmoo2_tests "[.orders-perf]". What is felt
// at every click is a page or a panel that is filled again; the goal there is less than 50 ms.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <format>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

#include "../../src/app/src/mod_orders.hpp"
#include "../../src/app/src/mod_windows.hpp"
#include "largest_game.hpp"
#include "mod_script_game.hpp"

using namespace openmoo2;
using namespace mod_script_game;

namespace {

// The same words as orders and as a page: there the names of the orders are functions that do nothing.
test::ModFiles worst(const std::string& id, const std::string& body) {
    test::ModFiles files = test::mod_files(id, "", R"("orders": ["press", "my_turn"])");
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    files.emplace_back("script/main.lua", "on('turn_end', function() end)");
    files.emplace_back(
        "script/window.lua",
        "local function go(act) " + body +
            " end\non('press', function() go(act) end) on('my_turn', function() go(act) end)\n"
            "local function nothing() end\n"
            "on('page', function() go({ tax = nothing, build = nothing, people = nothing, buy = nothing }) "
            "end)");
    return files;
}

double milliseconds(const std::function<void()>& work, int times = 1) {
    double best = 1e9;
    for (int n = 0; n < times; ++n) {
        const auto begin = std::chrono::steady_clock::now();
        work();
        best =
            std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
    }
    return best;
}

}  // namespace

TEST_CASE("mod orders: the time they take in the largest game", "[.orders-perf]") {
    save::SaveFile game = largest_game::made();
    const std::size_t colonies = largest_game::give_colonies(game);
    std::cout << std::format("{} empires, {} stars, {} ships, {} own colonies\n", game.player_count, game.star_count,
                             game.ship_count, colonies);
    const std::vector<std::array<std::string, 2>> all{
        {"64 tax rates", "for i = 1, 32 do act.tax(10) act.tax(20) end"},
        {"64 building lists", "for i = 1, 64 do act.build(i, 203) end"},
        {"64 times other work", "for i = 1, 64 do act.people(i, 'farmers', 'workers', 1) end"},
        {"64 refused orders", "for i = 1, 64 do act.buy(i) end"},
        {"what 20 colonies can build", "for i = 1, 20 do local a = game.can_build(i, 7) end"},
        {"what every colony can build", "for i = 1, game.own('colonies') do local a = game.can_build(i, 7) end"},
        {"what stands in every list", "for i = 1, game.own('colonies') do local a = game.item(i, 1) end"},
        {"all stars and fleets", "for i = 1, game.stars() do local a = game.star(i, 'open') end"},
        {"all leaders", "for i = 1, game.leaders() do local a = game.leader(i, 'level') end"},
        {"the research targets", "for i = 1, game.choices() do local a = game.choice(i, 'cost') end"}};
    for (const auto& [name, body] : all) {
        Game g("mod-orders-perf");
        for (int i = 0; i < 8; ++i) {
            const std::string id = std::format("test.worst{}", i);
            g.add(worst(id, body), id);
        }
        (void)g.begin();
        REQUIRE(g.session.mod_scripts->size() == 8);
        g.session.save = std::make_shared<const save::SaveFile>(game);
        g.session.comforts = ComfortFeatures{};
        const double plain = milliseconds([&] { REQUIRE(app::window_facts(g.session).has_value()); }, 3);
        const mods::Mod& mod = *g.session.mod_scripts->front().mod;
        std::string fault;
        const double page = milliseconds(
            [&] {
                app::WindowKeys keys;
                const auto facts = app::window_facts(g.session, {}, &keys);
                REQUIRE(facts.has_value());
                fault = mods::fill_window(mod, {}, *facts, "en").detail;
            },
            3);
        INFO(fault);
        CHECK(fault.empty());
        for (const mods::GameScript& s : *g.session.mod_scripts) {
            app::switch_orders(g.session, *s.mod, app::OrderSwitch::press, true);
            app::switch_orders(g.session, *s.mod, app::OrderSwitch::my_turn, true);
        }
        g.session.undo.observe(g.session);
        app::ModOrders one;
        const double press = milliseconds([&] { one = app::press_mod_button(g.session, 0, {.button = "go"}); });
        const double back = milliseconds([&] { (void)app::take_mod_orders_back(g.session, one); });
        std::size_t given = 0;
        const double turn = milliseconds([&] {
            while (const auto next = app::next_orders_of_turn(g.session)) {
                given += next->given;
            }
        });
        std::cout << std::format(
            "{}: a page that asks this {:.1f} ms (facts of every window alone {:.1f}), one press {:.0f} ms ({} given, "
            "{} "
            "not), back {:.1f} ms, eight mods at the start of a turn {:.0f} ms ({} given)\n",
            name, page, plain, press, one.given, one.lines.size() - one.given, back, turn, given);
    }
}
