// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The largest game there can be, for measurements by hand: 13 empires, three times the stars, all places for ships
// taken. Made from made-up names; nobody plays it.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "../save/wide_game.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace largest_game {

using namespace openmoo2;

inline save::SaveFile made() {
    constexpr std::array<sim::HumanSetup, 1> kHuman{{{5, 0}}};
    sim::NewGameSettings settings;
    settings.players = 8;
    settings.galaxy_size = 3;
    settings.tech_level = 2;
    auto input = test::make_input(settings, 0x0515'6700, test::plain_picks(), kHuman);
    input.room_for_ships = true;
    static const sim::GalaxyInputs inputs = test::synthetic_inputs();
    auto stars = sim::new_game_galaxy_settings(settings, input.start, test::rules().leaders, 0x0515'6700);
    const std::vector<std::string> largest{"opt.galaxy.triple_stars"};
    stars.options = sim::galaxy_options_from(largest);
    const auto galaxy = sim::generate_galaxy(test::rules().galaxy, inputs, stars);
    REQUIRE(galaxy.has_value());
    input.galaxy = *galaxy;
    auto made = save::build_new_game_save(input, "new");
    REQUIRE(made.has_value());
    save::SaveFile game = test::many_empires(*made);
    const save::Ship some = *std::ranges::find_if(game.ships, [](const save::Ship& x) { return x.used(); });
    game.ships.resize(static_cast<std::size_t>(sim::kMostShipSlots));  // no game has more
    for (std::size_t i = 0; i < game.ships.size(); ++i) {
        if (i >= game.ship_count || !game.ships[i].used()) {
            game.ships[i] = some;
            game.ships[i].owner = game.ships[i].raw[0x63] = static_cast<std::uint8_t>(i % game.player_count);
        }
    }
    game.ship_count = static_cast<std::uint16_t>(game.ships.size());
    return game;
}

// All free planets and colony records for the first empire, each a copy of its first colony.
inline std::size_t give_colonies(save::SaveFile& game) {
    constexpr std::size_t kPlanetWord = 2;
    const auto first =
        std::ranges::find_if(game.colonies, [](const save::Colony& c) { return c.used() && c.owner == 0; });
    REQUIRE(first != game.colonies.end());
    const save::Colony like = *first;
    std::size_t slot = 0;
    for (std::size_t p = 0; p < game.planets.size(); ++p) {
        if (game.planets[p].colony != 0xFFFF || game.planets[p].star >= game.star_count) {
            continue;
        }
        while (slot < game.colonies.size() && game.colonies[slot].used()) {
            ++slot;
        }
        if (slot == game.colonies.size()) {
            break;
        }
        save::Colony& c = game.colonies[slot] = like;
        c.planet = static_cast<std::uint16_t>(p);
        c.raw[kPlanetWord] = static_cast<std::uint8_t>(p & 0xFFU);
        c.raw[kPlanetWord + 1] = static_cast<std::uint8_t>(p >> 8U);
        game.planets[p].colony = static_cast<std::uint16_t>(slot);
    }
    game.header.colony_slot_high_water =
        static_cast<decltype(game.header.colony_slot_high_water)>(game.colonies.size());
    return static_cast<std::size_t>(
        std::ranges::count_if(game.colonies, [](const save::Colony& c) { return c.used() && c.owner == 0; }));
}

}  // namespace largest_game
