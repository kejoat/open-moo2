// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A measure, not a test: how long the numbers of all colonies and a whole turn take in the largest game, every place
// for a colony taken and each one full of people and buildings (#2943). By hand: openmoo2_tests "[.colony-perf]".
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

#include "largest_game.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;

TEST_CASE("colonies: the time of their numbers and of a turn in the largest game", "[.colony-perf]") {
    constexpr int kControl = 0x28, kPeople = 0x0A, kWords = 0x0C, kBuildings = 0x136, kMorePeople = 12;
    save::SaveFile game = largest_game::made();
    const std::size_t all = largest_game::give_colonies(game);
    auto start = save::to_turn_state(game, "perf");
    REQUIRE(start.has_value());
    int colonies = 0;
    for (int e = 0; e < start->num_players; ++e) {
        start->players.w8(e, kControl, e % 6);  // computer players of every kind
    }
    for (int c = 0; c < start->num_colonies; ++c) {
        if (start->colonies.i8(c, 0) < 0) {
            continue;
        }
        const int owner = c % start->num_players;
        ++colonies;
        start->colonies.w8(c, 0, owner);
        start->colonies.w8(c, kPeople, kMorePeople);
        for (int k = 0; k < kMorePeople; ++k) {
            start->colonies.w32(c, kWords + 4 * k,
                                static_cast<std::uint32_t>(owner) | sim::layout_of(start->players).home_bits(owner) |
                                    (static_cast<std::uint32_t>(k % 3) << 7) | 0x200U);
        }
        for (int b = 1; b < 49; ++b) {
            start->colonies.w8(c, kBuildings + b, (b + c) % 3 == 0 ? 0 : 1);
        }
    }
    std::cout << std::format("{} empires, {} stars, {} colonies ({} given), {} ships\n", start->num_players,
                             start->num_stars, colonies, all, start->num_ships);
    const auto report = [](const char* what, int times, const std::function<void()>& work) {
        std::vector<double> ms;
        for (int n = 0; n < times; ++n) {
            const auto from = std::chrono::steady_clock::now();
            work();
            ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
        }
        std::ranges::sort(ms);
        std::cout << std::format("{}: least {:.3f} ms, quarter {:.3f}, median {:.3f}\n", what, ms.front(),
                                 ms[ms.size() / 4], ms[ms.size() / 2]);
    };
    sim::EconomyState numbers;
    numbers.players = start->players;
    numbers.colonies = start->colonies;
    numbers.planets = start->planets;
    numbers.stars = start->stars;
    numbers.leaders = start->leaders;
    numbers.ships = start->ships;
    numbers.num_players = start->num_players;
    numbers.num_colonies = start->num_colonies;
    numbers.num_ships = start->num_ships;
    const auto read = sim::TurnRules::from_rule_file(*test::rules().numbers);
    REQUIRE(read.has_value());
    const sim::TurnRules& rules = *read;
    report("the numbers of all colonies", 200, [&] { sim::Economy(numbers, rules.economy).all_colony_calculations(); });
    report("a whole turn", 15, [&] {
        auto state = *start;
        REQUIRE(sim::run_turn(state, rules).ok);
    });
}
