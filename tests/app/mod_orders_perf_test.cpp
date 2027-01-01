// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How long the orders of mods (#2847) take in the largest game, by hand: openmoo2_tests "[.orders-perf]".
#include <algorithm>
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

test::ModFiles worst(const std::string& id, const std::string& body) {
    test::ModFiles files = test::mod_files(id, "", R"("orders": ["press", "my_turn"])");
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    files.emplace_back("script/main.lua", "on('turn_end', function() end)");
    files.emplace_back("script/window.lua", "local function go() " + body + " end on('press', go) on('my_turn', go)");
    return files;
}
double milliseconds(const std::function<void()>& work) {
    const auto begin = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
}

}  // namespace

TEST_CASE("mod orders: the time they take in the largest game", "[.orders-perf]") {
    save::SaveFile game = largest_game::made();
    const std::size_t colonies = largest_game::give_colonies(game);
    std::cout << std::format("{} empires, {} stars, {} ships, {} own colonies\n", game.player_count, game.star_count,
                             game.ship_count, colonies);
    for (const auto& [name, body] : std::vector<std::pair<std::string, std::string>>{
             {"64 tax rates", "for i = 1, 32 do act.tax(10) act.tax(20) end"},
             {"64 building lists", "for i = 1, 64 do act.build(i, 203) end"},
             {"64 times other work", "for i = 1, 64 do act.people(i, 'farmers', 'workers', 1) end"},
             {"64 refused orders", "for i = 1, 64 do act.buy(i) end"},
             {"a look at everything first",
              "for i = 1, game.own('colonies') do for n = 1, 48 do local a = game.can_build(i, n) end end "
              "act.tax(10)"}}) {
        Game g("mod-orders-perf");
        for (int i = 0; i < 8; ++i) {
            const std::string id = std::format("test.worst{}", i);
            g.add(worst(id, body), id);
        }
        (void)g.begin();
        REQUIRE(g.session.mod_scripts->size() == 8);
        g.session.save = std::make_shared<const save::SaveFile>(game);
        g.session.comforts = ComfortFeatures{};
        app::WindowKeys keys;
        const double plain = milliseconds([&] { REQUIRE(app::window_facts(g.session).has_value()); });
        const double facts = milliseconds([&] {
            const auto out = app::window_facts(g.session, {}, &keys);
            INFO((out ? std::string{} : out.error()));
            REQUIRE(out.has_value());
        });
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
            "{}: facts {:.1f} ms (without those for orders {:.1f}), one press {:.0f} ms ({} given, "
            "{} not), back {:.1f} ms, eight mods at the start of a turn {:.0f} ms ({} given)\n",
            name, facts, plain, press, one.given, one.lines.size() - one.given, back, turn, given);
    }
}
