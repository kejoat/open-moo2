// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Several people at one computer: ships that one of them scraps or unloads stand on the maps of the others until the
// turn runs (#1617), like ships that were sent away (seats_orders_seen_test.cpp). No game data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/save/colony_state.hpp"
#include "two_people.hpp"

using namespace openmoo2;
using namespace two_people;

TEST_CASE("seats: ships another person has scrapped stay on the map until the turn runs", "[app][hotseat]") {
    Game g;
    g.put(g.ships[0], g.theirs);
    g.put(g.ships[1], g.theirs);
    const std::string before = g.seen(), own_before = g.seen(1);
    REQUIRE(before.ends_with(" 1 "));  // the demand to remove them is offered

    g.order(sim::ScrapShips{.ships = {g.ships[0]}});
    REQUIRE(g.s.save->ships[g.ships[0]].mode == save::kShipFreeMode);
    CHECK(g.seen() == before);
    CHECK(g.seen(1) != own_before);  // their owner sees his order
    // The other one goes as well, after it was sent home first.
    g.order(sim::MoveShips{.ships = {g.ships[1]}, .star = static_cast<std::uint8_t>(g.own)});
    g.order(sim::ScrapShips{.ships = {g.ships[1]}});
    CHECK(g.seen() == before);

    // The demand itself does not tell it either.
    auto state = save::to_turn_state(*g.s.save, "test");
    REQUIRE(state.has_value());
    const auto demanded =
        sim::apply_command(*state, *app::play_rules(g.s),
                           {.player = 0, .order = sim::Demand{.other = 1, .kind = kRemoveFleet}, .consent = true});
    INFO(demanded.message);
    CHECK(demanded.ok());

    SECTION("a save keeps it") {
        g.save_and_load();
        CHECK(g.seen() == before);
        CHECK(g.s.save->before_orders.ships.size() == 2);
        // Without the lines (an original save) nobody knows it, and those of an earlier turn count no more.
        const auto lines = save::before_orders_lines(*g.s.save);
        auto bare = std::make_shared<save::SaveFile>(*g.s.save);
        save::read_before_orders(*bare, {});
        CHECK(bare->before_orders.ships.empty());
        ++bare->header.stardate_x10;
        save::read_before_orders(*bare, lines);
        CHECK(bare->before_orders.ships.empty());
    }
    SECTION("taken back") {
        g.s.viewer = 1;
        for (int k = 0; k < 3; ++k) {
            REQUIRE(g.s.undo.take_back(g.s).has_value());
        }
        CHECK(g.s.save->before_orders.ships.empty());
        CHECK(g.seen() == before);
        CHECK(g.seen(1) == own_before);
    }
}

TEST_CASE("seats: transports another person has unloaded stay on the map until the turn runs", "[app][hotseat]") {
    Game g;
    g.put(g.ships[2], g.own);
    g.edit([&](sim::TurnState& t) { t.colonies.w16(g.colony, 0x130, 0); });  // room in the barracks
    const std::string before = g.seen(), own_before = g.seen(1);
    g.order(sim::UnloadTransports{.colony = g.colony, .ships = {g.ships[2]}});
    REQUIRE(g.s.save->ships[g.ships[2]].mode == save::kShipFreeMode);
    CHECK(g.seen() == before);
    CHECK(g.seen(1) != own_before);
    g.save_and_load();
    CHECK(g.seen() == before);
}

TEST_CASE("seats: a ship scrapped between two stars flies on for the others", "[app][hotseat]") {
    for (const bool reached : {false, true}) {  // with the technology it still takes orders: its goal is a secret
        INFO(reached);
        Game g;
        g.edit([&](sim::TurnState& t) {
            t.ships.w8(g.ships[0], kShipMode, 1);
            t.ships.w16(g.ships[0], kShipStar, 500 + g.theirs);
            t.ships.w8(g.ships[0], kShipTurns, 3);
            t.ships.w16(g.ships[0], kShipX, t.stars.u16(g.theirs, kStarX) + 7);
            t.ships.w16(g.ships[0], kShipY, t.stars.u16(g.theirs, kStarY));
            t.players.w8(1, kTechnology, reached ? 3 : 0);
        });
        const std::string before = g.seen();
        g.order(sim::ScrapShips{.ships = {g.ships[0]}});
        CHECK(g.seen() == before);
        g.save_and_load();
        CHECK(g.seen() == before);
        const auto map = app::session_galaxy_view(g.s);
        REQUIRE(map.has_value());
        CHECK(save::fleet_of_slot(*g.s.save, *map, g.ships[0]).has_value());
    }
}

TEST_CASE("seats: Classic and a game of one person show no ship that is gone", "[app][hotseat]") {
    Game classic(save::SidecarMode::classic);
    classic.put(classic.ships[0], classic.theirs);
    const std::string before = classic.seen();
    classic.order(sim::ScrapShips{.ships = {classic.ships[0]}});
    CHECK(classic.seen() != before);

    Game one;
    auto alone = std::make_shared<save::SaveFile>(*one.s.save);
    save::set_game_mode(*alone, save::GameMode::single);
    one.s.save = std::move(alone);
    one.order(sim::ScrapShips{.ships = {one.ships[0]}});
    CHECK(one.s.save->before_orders.ships.empty());
}

// A new ship put into a build list is made at once, and in the record of the scrapped one.
TEST_CASE("seats: a new ship in the record of a scrapped one shows neither of them wrongly", "[app][hotseat]") {
    Game g;
    g.put(g.ships[0], g.theirs);
    const std::string before = g.seen();
    g.order(sim::ScrapShips{.ships = {g.ships[0]}});
    sim::SetBuildQueue build{.colony = g.colony};
    build.items[0] = kNewShipItem;
    g.order(build);
    REQUIRE(g.s.save->ships[g.ships[0]].mode == 6);  // the new one waits to be built in that very record
    CHECK(g.seen() == before);
    g.save_and_load();
    CHECK(g.seen() == before);
    // Taken off the list again: the record is free, with the new design in it.
    g.order(sim::SetBuildQueue{.colony = g.colony});
    REQUIRE(g.s.save->ships[g.ships[0]].mode == save::kShipFreeMode);
    CHECK(g.seen() == before);
    g.save_and_load();
    CHECK(g.seen() == before);
}

TEST_CASE("seats: a ship another person sends to be refitted stays as it was until the turn runs", "[app][hotseat]") {
    Game g;
    g.put(g.ships[0], g.own);
    const auto refit = g.refit();
    const std::string before = g.seen(), own_before = g.seen(1);
    g.order(refit);
    REQUIRE(g.s.save->ships[g.ships[0]].mode > 2);
    CHECK(g.seen() == before);
    CHECK(g.seen(1) != own_before);
    g.save_and_load();
    CHECK(g.seen() == before);
}

// The first version kept the number of people and the bases alone, a base by its place in the order of the window.
TEST_CASE("before orders: a line of the first version still tells the people and the bases", "[app][hotseat][saves]") {
    Game g;
    save::SaveFile game = *g.s.save;
    const int live = game.colonies[g.colony].population;
    for (const auto& [people, bases] : {std::pair{live + 1, 1}, {live - 1, 0x42}, {live, 0}}) {
        CAPTURE(people, bases);
        save::read_before_orders(
            game, {std::to_string(save::full_stardate(game)) + " colony " + std::to_string(g.colony) + " " +
                   std::to_string(people) + " " + std::to_string(bases)});
        REQUIRE(game.before_orders.colonies.size() == 1);
        const auto window = [&](sim::PlayerId viewer) {
            const auto v = save::to_star_system_view(game, static_cast<std::uint16_t>(g.own), viewer, "test",
                                                     app::session_view_options(g.s));
            REQUIRE(v.has_value());
            const auto slot = std::ranges::find(v->slots, g.colony, &sim::SystemSlot::colony);
            REQUIRE(slot != v->slots.end());
            return *slot;
        };
        std::vector<std::uint8_t> expected;
        for (std::size_t n = 0; n < sim::kSpecialBuildingOrder.size(); ++n) {
            if (((bases >> n) & 1) != 0) {
                expected.push_back(sim::kSpecialBuildingOrder[n]);
            }
        }
        CHECK(window(0).population == people);
        CHECK(window(0).special_buildings == expected);
        CHECK(window(1).population == live);  // his own
    }
}

TEST_CASE("before orders: lines that do not fit the game are left out", "[app][hotseat][saves]") {
    Game g;
    g.order(sim::ScrapShips{.ships = {g.ships[0]}});
    const auto lines = save::before_orders_lines(*g.s.save);
    REQUIRE(lines.size() == 1);
    const std::string& good = lines.front();
    const std::string date = good.substr(0, good.find(' ') + 1);
    const std::string record = good.substr(good.rfind(' ') + 1);
    const auto kept = [&g](const std::vector<std::string>& given) {
        save::SaveFile game = *g.s.save;
        save::read_before_orders(game, given);
        return game.before_orders.ships.size() + game.before_orders.colonies.size();
    };
    CHECK(kept({good}) == 1);
    CHECK(kept({good, good}) == 1);
    CHECK(kept({date + "colony " + std::to_string(g.colony) + " 8 127"}) == 1);
    CHECK(kept({date + "people " + std::to_string(g.colony) + " 5 1 1 2"}) == 1);
    std::string crowd = date + "people " + std::to_string(g.colony) + " 5";
    for (int k = 0; k < 43; ++k) {
        crowd += " 1";
    }
    std::string nowhere = record;
    nowhere.replace(2 * kShipStar, 4, "ff01");  // star 511
    std::string nobody = record;
    nobody.replace(2 * kShipOwner, 2, "0f");
    for (const std::string& bad :
         {date,
          date + "ship",
          date + "ship 3",
          date + "ship x " + record,
          date + "ship 60000 " + record,
          date + "ship " + std::to_string(g.ships[1]) + " " + record,  // a ship on the map stands there
          date + "ship " + std::to_string(g.ships[0]) + " " + record.substr(2),
          good + "0",
          date + "ship " + std::to_string(g.ships[0]) + " " + nowhere,
          date + "ship " + std::to_string(g.ships[0]) + " " + nobody,
          date + "colony 9999 8 1",
          date + "colony 0 200 1",
          date + "colony 0 8 128",
          date + "colony 0 8",
          date + "colony 0 8 1 1",
          date + "moon 1 2",
          crowd,
          date + "people",
          date + "people 9999 5 1",
          date + "people 0",
          date + "people 0 5 15",
          date + "people 0 5 x",
          date + "people 0 5 4294967296",
          date + "people 0 562949953421312 1"}) {
        INFO(bad);
        CHECK(kept({bad}) == 0);
    }
}
