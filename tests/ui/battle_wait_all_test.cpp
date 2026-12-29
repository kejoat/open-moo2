// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's key for all ships of a battle to wait (#699), on an invented battle with ship initiative: two ships of a
// person and one of a computer player.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "wait_battle.hpp"

using namespace openmoo2;
namespace sf = sim::sf;
using WaitAll = ui::TacticalScreen::WaitAll;

using test::WaitBattle;

TEST_CASE("battle: with one key all own ships let the enemy act first (#699)", "[ui][tactical]") {
    WaitBattle p;
    const int round = p.state->round;
    CHECK(p.screen->let_all_wait() == WaitAll::started);
    p.ticks();
    REQUIRE(p.screen->waiting());
    CHECK(p.state->current == p.first);  // not the other own ship: it waited without being asked
    CHECK_FALSE(p.to_act(p.foe));        // the enemy has acted
    CHECK(p.to_act(p.first));            // no own ship lost its turn
    CHECK(p.to_act(p.other));
    CHECK(p.state->round == round);

    // Now nobody is left to wait for: nothing changes.
    const std::string before = sim::format_tactical_state(*p.state);
    CHECK(p.screen->let_all_wait() == WaitAll::nobody);
    CHECK(sim::format_tactical_state(*p.state) == before);
    p.screen->order({sim::TacticalOrder::Kind::done});
    p.ticks();
    CHECK(p.state->current == p.other);  // the next one is the player's again
}

TEST_CASE("battle: the key of a second person at the computer leaves the first one's ships waiting (#2191)",
          "[ui][tactical]") {
    WaitBattle p(true);
    p.state->turn_list[1] = static_cast<std::int16_t>(p.foe);  // the ship of the second person comes in between
    p.state->turn_list[2] = static_cast<std::int16_t>(p.other);
    REQUIRE(p.screen->let_all_wait() == WaitAll::started);
    p.ticks();
    REQUIRE(p.state->current == p.foe);
    CHECK(p.screen->let_all_wait() == WaitAll::started);
    p.ticks();
    REQUIRE(p.screen->waiting());
    CHECK(p.state->current == p.first);  // the other ship of the first person has waited without being asked
    CHECK(p.to_act(p.other));            // and nobody has lost a turn
    CHECK(p.to_act(p.foe));
    p.screen->order({sim::TacticalOrder::Kind::done});
    p.ticks();
    CHECK(p.state->current == p.foe);  // each ship waits once
}

TEST_CASE("battle: WAIT for one ship stays as it was (#699)", "[ui][tactical]") {
    WaitBattle p;
    p.screen->order({sim::TacticalOrder::Kind::wait});
    p.ticks();
    CHECK(p.to_act(p.foe));  // the other own ship is asked first
    CHECK(p.state->current == p.other);
}

TEST_CASE("battle: all ships wait only when an enemy still acts in the same turn (#699)", "[ui][tactical]") {
    WaitBattle p;
    p.state->turn_list[2] = static_cast<std::int16_t>(-1);  // it has acted
    CHECK(p.screen->let_all_wait() == WaitAll::nobody);
    CHECK(p.state->current == p.first);
    p.state->turn_list[2] = static_cast<std::int16_t>(p.foe);
    p.state->combat.ships.w8(p.foe, sf::departed, 1);  // it is gone
    CHECK(p.screen->let_all_wait() == WaitAll::nobody);
    p.state->combat.ships.w8(p.foe, sf::departed, 0);
    ui::InputEvent options;
    options.type = ui::InputEvent::Type::key_down;
    options.key = ui::Key::character;
    options.character = 'o';
    p.screen->handle(options);  // behind the open options panel no order is given
    p.screen->tick();
    CHECK(p.screen->let_all_wait() == WaitAll::not_now);
    CHECK(p.state->current == p.first);
}

TEST_CASE("battle: ships that wait one by one are counted, the key for all is not (#1053)", "[ui][tactical]") {
    WaitBattle p;
    CHECK(p.screen->single_waits() == 0);
    CHECK(p.screen->wait_line().empty());  // nothing names the key unless the program says so
    ui::InputEvent wait;
    wait.type = ui::InputEvent::Type::key_down;
    wait.key = ui::Key::character;
    wait.character = 'w';
    p.screen->handle(wait);
    CHECK(p.screen->single_waits() == 1);
    p.ticks();
    CHECK(p.screen->let_all_wait() == WaitAll::started);
    CHECK(p.screen->single_waits() == 1);
}
