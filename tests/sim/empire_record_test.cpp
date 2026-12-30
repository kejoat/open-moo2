// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a game notes about a person's empire (#2416): the numbers of a turn, colonies, ships and wars from its reports,
// and the lines of a save, also damaged ones. Whole turns: tests/app/empire_records_test.cpp.
#include "openmoo2/sim/empire_record.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/map_counts.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_message.hpp"

using namespace openmoo2::sim;
using Count = MapCountKind;

namespace {

constexpr int kInvaders = 8, kMonster = 11;  // owner codes of a game with 8 empires
constexpr int kMe = 0, kKnown = 1, kStranger = 2;

// Three empires; the first one has met the second one only and owns the colonies 0 and 1 on the planets 4 and 9.
std::unique_ptr<TurnState> game_at(int turn) {
    auto s = std::make_unique<TurnState>();
    s->num_players = 3;
    s->num_colonies = 3;
    s->stardate = 35000 + turn;
    const auto colony = [&s](int c, int owner, int planet) {
        s->colonies.w8(c, 0, owner);
        s->colonies.w16(c, 2, planet);
    };
    colony(0, kMe, 4);
    colony(1, kMe, 9);
    colony(2, kKnown, 11);
    s->players.w8(kMe, 0x584 + kKnown, 1);
    s->players.w16(kMe, 0xB2, 0xFFFB);  // -5 BC
    s->players.w16(kMe, 0xAA, 40);
    s->players.w16(kMe, 0xAC, 30);
    s->players.w16(kMe, 0xB0, 0xFFFF);  // one food is missing
    s->players.w16(kMe, 0xA6, 12);
    s->players.w16(kMe, 0x3C, 6);
    s->players.w16(kMe, 0x3A, 8);
    return s;
}
// What a turn reports at the moment it happens (Ctx::count in turn.cpp).
void report(TurnState& s, Count kind, int who, int whom, int planet = -1, bool fought = true) {
    s.effects.push_back(
        {25, kMapCountEffect, {static_cast<std::int64_t>(kind), who, whom, -1, planet, fought ? 1 : 0}});
}
// The message about a finished item: ships have the codes below -99.
void finished(TurnState& s, int empire, int item, bool refit = false) {
    const Message m = colony_message(ColonyNote::produced, 4).w(4, item);
    push_message(s, empire, refit ? refit_message(m) : m);
}

}  // namespace

TEST_CASE("empire record: the numbers of every turn, once each", "[sim][record]") {
    EmpireRecord r;
    note_turn(r, *game_at(6), kMe, 0);
    CHECK(r.empty());  // nothing is noted before it has begun
    begin_record(r, *game_at(6), kMe);
    CHECK(r.since == 6);
    note_turn(r, *game_at(7), kMe, 0);
    note_turn(r, *game_at(7), kMe, 0);
    REQUIRE(r.turns.size() == 2);
    CHECK(r.turns.back() == TurnNumbers{.turn = 7,
                                        .income = -5,
                                        .production = 40,
                                        .research = 30,
                                        .food = -1,
                                        .population = 12,
                                        .command_used = 6,
                                        .command_points = 8});
    begin_record(r, *game_at(9), kMe);  // it has begun already
    CHECK(r.since == 6);
    note_turn(r, *game_at(9), kMe, 0);  // an older program played turn 8
    CHECK(r.turns.size() == 3);
    for (int turn = 10; turn < 10 + static_cast<int>(kMostRecordTurns); ++turn) {
        note_turn(r, *game_at(turn), kMe, 0);
    }
    CHECK(r.turns.size() == kMostRecordTurns);
    CHECK(r.turns.front().turn == 10);
}

TEST_CASE("empire record: what happened to planets in turns an older program played is not guessed (#2485)",
          "[sim][record]") {
    EmpireRecord r;
    begin_record(r, *game_at(6), kMe);
    note_turn(r, *game_at(7), kMe, 0);
    const auto later = [](int turn) {  // planet 9 was lost and planet 11 conquered meanwhile
        auto s = game_at(turn);
        s->colonies.w8(1, 0, kKnown);
        s->colonies.w8(2, 0, kMe);
        return s;
    };
    begin_record(r, *later(9), kMe);
    CHECK(r.planets == std::vector<std::uint16_t>{4, 11});
    auto s = later(10);
    s->num_colonies = 4;
    s->colonies.w8(3, 0, kMe);  // founded in the turn that is noted
    s->colonies.w16(3, 2, 20);
    note_turn(r, *s, kMe, 0);
    CHECK(r.founded == 1);
    CHECK(r.conquered == 0);
    CHECK(r.colonies_lost == 0);
    CHECK(r.since == 6);
    // Without a gap a colony founded by an order, before the turn runs, counts as ever.
    s->num_colonies = 5;
    s->colonies.w8(4, 0, kMe);
    s->colonies.w16(4, 2, 21);
    begin_record(r, *s, kMe);
    s->stardate += 1;
    note_turn(r, *s, kMe, 0);
    CHECK(r.founded == 2);
}

TEST_CASE("empire record: colonies founded, conquered and lost, ships built and scrapped", "[sim][record]") {
    EmpireRecord r;
    begin_record(r, *game_at(0), kMe);
    auto s = game_at(1);
    s->num_colonies = 5;
    s->colonies.w8(1, 0, kKnown);  // planet 9 is lost
    s->colonies.w8(2, 0, kMe);     // planet 11 is taken
    s->colonies.w8(3, 0, kMe);     // planets 12 and 13 are new
    s->colonies.w16(3, 2, 12);
    s->colonies.w8(4, 0, kMe);
    s->colonies.w16(4, 2, 13);
    report(*s, Count::colony_lost, kKnown, kMe, 11);
    report(*s, Count::colony_lost, kMe, kKnown, 9);
    finished(*s, kMe, -100);
    finished(*s, kMe, 7);        // a building
    finished(*s, kKnown, -101);  // of the other empire
    note_turn(r, *s, kMe, 3);
    CHECK(r.founded == 2);
    CHECK(r.conquered == 1);
    CHECK(r.colonies_lost == 1);
    CHECK(r.ships_built == 1);
    CHECK(r.ships_scrapped == 3);
    CHECK(r.planets == std::vector<std::uint16_t>{4, 11, 12, 13});
    // Without the planets (a copy at another computer) nothing is taken for new.
    r.planets.clear();
    r.has_planets = false;
    s->effects.clear();
    note_turn(r, *s, kMe, 0);
    CHECK(r.founded == 2);
}

TEST_CASE("empire record: the wars, and nobody is named whom the empire has not met", "[sim][record]") {
    EmpireRecord r;
    begin_record(r, *game_at(0), kMe);
    auto s = game_at(1);
    report(*s, Count::battle_won, kMe, kKnown);
    report(*s, Count::ship_lost, kKnown, kMe);
    report(*s, Count::ship_lost, kKnown, kMe);
    report(*s, Count::ship_lost, kMe, kKnown);
    report(*s, Count::battle_won, kKnown, kMe);
    report(*s, Count::battle_drawn, kMonster, kMe);
    report(*s, Count::battle_won, kInvaders, kMe);
    report(*s, Count::battle_won, kStranger, kMe);
    report(*s, Count::ship_lost, kMe, -1);             // lost without anybody
    report(*s, Count::battle_won, kKnown, kStranger);  // not his war
    note_turn(r, *s, kMe, 0);
    REQUIRE(r.wars.size() == 4);
    CHECK(r.wars[0] == WarRow{.foe = kKnown, .won = 1, .lost = 1, .destroyed = 2, .ships_lost = 1});
    CHECK(r.wars[1] == WarRow{.foe = kFoeMonsters, .drawn = 1});
    CHECK(r.wars[2] == WarRow{.foe = kFoeInvaders, .lost = 1});
    CHECK(r.wars[3] == WarRow{.foe = kFoeUnknown, .lost = 1, .ships_lost = 1});
    // Unarmed ships that were caught without a battle: the window of the turn names no attacker.
    auto later = game_at(2);
    report(*later, Count::ship_lost, kMe, kKnown, -1, false);
    note_turn(r, *later, kMe, 0);
    CHECK(r.wars[0].ships_lost == 1);
    CHECK(r.wars[3].ships_lost == 2);
}

TEST_CASE("empire record: the last battles against an empire are booked to it, though the contact ends (#2416)",
          "[sim][record]") {
    constexpr int kContact = 0x584, kEverMet = 0x60F;
    EmpireRecord r;
    begin_record(r, *game_at(0), kMe);
    auto s = game_at(1);
    s->players.w8(kMe, kEverMet + kKnown, 1);
    s->players.w8(kMe, kContact + kKnown, 0);  // its last colony fell in this turn: the turn end breaks the contact
    report(*s, Count::battle_won, kMe, kKnown);
    report(*s, Count::ship_lost, kKnown, kMe);
    report(*s, Count::battle_won, kMe, kStranger);
    note_turn(r, *s, kMe, 0);
    REQUIRE(r.wars.size() == 2);
    CHECK(r.wars[0] == WarRow{.foe = kKnown, .won = 1, .destroyed = 1});
    CHECK(r.wars[1] == WarRow{.foe = kFoeUnknown, .won = 1});
}

TEST_CASE("empire record: a refit is no new ship, and the builder has built it, whoever holds the colony now (#2416)",
          "[sim][record]") {
    EmpireRecord r;
    begin_record(r, *game_at(0), kMe);
    auto s = game_at(1);
    // The economy reports every finished ship, refits, too, by the colony alone. Colony 1 falls to the other empire
    // later in the turn, colony 2 to this one.
    const auto done = static_cast<std::int64_t>(EffectKind::ship_completion);
    for (const int colony : {0, 1, 1, 1, 2}) {
        s->effects.push_back({22, "economy", {done, colony, 0}});
    }
    s->colonies.w8(1, 0, kKnown);
    s->colonies.w8(2, 0, kMe);
    finished(*s, kMe, -103, true);
    finished(*s, kMe, -104);
    finished(*s, kMe, -105);
    finished(*s, kMe, -107);
    finished(*s, kKnown, -106);
    note_turn(r, *s, kMe, 0);
    CHECK(r.ships_built == 3);
    // The colony that is held no more is lost, too, and nothing else is.
    CHECK(r.colonies_lost == 1);
}

TEST_CASE("empire record: a planet that changes hands twice in a turn is counted right (#2416)", "[sim][record]") {
    const auto after = [](auto change) {
        EmpireRecord r;
        begin_record(r, *game_at(0), kMe);  // holds the planets 4 and 9
        auto s = game_at(1);
        change(*s);
        note_turn(r, *s, kMe, 0);
        return r;
    };
    const auto new_colony = [](TurnState& s) {
        s.num_colonies = 4;
        s.colonies.w8(3, 0, kMe);
        s.colonies.w16(3, 2, 20);
    };
    SECTION("conquered and lost again, and another one founded") {
        const EmpireRecord r = after([&](TurnState& s) {
            report(s, Count::colony_lost, kKnown, kMe, 11);
            report(s, Count::colony_lost, kMe, kKnown, 11);
            new_colony(s);
        });
        CHECK(r.founded == 1);
        CHECK(r.conquered == 1);
        CHECK(r.colonies_lost == 1);
    }
    SECTION("lost and taken back, and another one founded") {
        const EmpireRecord r = after([&](TurnState& s) {
            report(s, Count::colony_lost, kMe, kKnown, 9);
            report(s, Count::colony_lost, kKnown, kMe, 9);
            new_colony(s);
        });
        CHECK(r.founded == 1);
        CHECK(r.conquered == 1);
        CHECK(r.colonies_lost == 1);
    }
    SECTION("the last colonies are lost once, not again in every later turn") {
        EmpireRecord r;
        begin_record(r, *game_at(0), kMe);
        for (int turn = 1; turn <= 3; ++turn) {
            auto s = game_at(turn);
            s->colonies.w8(0, 0, kKnown);
            s->colonies.w8(1, 0, kKnown);
            note_turn(r, *s, kMe, 0);
            CHECK(r.colonies_lost == 2);
        }
        EmpireRecords all;
        all[0] = r;
        CHECK(records_from_lines(record_lines(all)) == all);  // a save keeps that it has none
    }
    SECTION("founded and destroyed in one turn, and an outpost gone without a report") {
        const EmpireRecord r = after([](TurnState& s) {
            report(s, Count::colony_lost, kMe, -1, 20);
            s.colonies.w8(1, 0, 0xFF);
        });
        CHECK(r.founded == 1);
        CHECK(r.conquered == 0);
        CHECK(r.colonies_lost == 2);
        CHECK(r.planets == std::vector<std::uint16_t>{4});
    }
}

TEST_CASE("empire record: ships sold for a debt count as scrapped (#2416)", "[sim][record]") {
    EmpireRecord r;
    begin_record(r, *game_at(0), kMe);
    auto s = game_at(1);
    s->effects.push_back({31, "deficit", {kMe, 6, 3, 25, 14}});
    s->effects.push_back({31, "deficit", {kMe, 6, 3, 25, 15}});
    s->effects.push_back({31, "deficit", {kMe, 1, 4, 10, 7}});      // a building
    s->effects.push_back({31, "deficit", {kKnown, 6, 3, 25, 16}});  // of the other empire
    note_turn(r, *s, kMe, 1);
    CHECK(r.ships_scrapped == 3);
}

TEST_CASE("empire record: a ship caught without a battle names nobody, also with a battle elsewhere (#2416)",
          "[sim][record]") {
    EmpireRecord r;
    begin_record(r, *game_at(0), kMe);
    auto s = game_at(1);
    report(*s, Count::battle_won, kMe, kKnown);            // at one star
    report(*s, Count::ship_lost, kMe, kKnown);             // in it
    report(*s, Count::ship_lost, kMe, kKnown, -1, false);  // at another one
    note_turn(r, *s, kMe, 0);
    REQUIRE(r.wars.size() == 2);
    CHECK(r.wars[0] == WarRow{.foe = kKnown, .won = 1, .ships_lost = 1});
    CHECK(r.wars[1] == WarRow{.foe = kFoeUnknown, .ships_lost = 1});
}

TEST_CASE("empire record: its lines come back as they were", "[sim][record][save]") {
    EmpireRecords all;
    CHECK(record_lines(all).empty());
    begin_record(all[0], *game_at(3), kMe);
    note_turn(all[0], *game_at(4), kMe, 2);
    all[0].wars = {{.foe = 1, .won = 2, .lost = 3, .drawn = 4, .destroyed = 5, .ships_lost = 6},
                   {.foe = kFoeMonsters, .won = 1}};
    begin_record(all[12], *game_at(3), kKnown);
    all[12].planets.clear();
    for (std::uint16_t p = 0; p < 100; ++p) {
        all[12].planets.push_back(static_cast<std::uint16_t>(p * 13));
    }
    std::size_t odd = 9;
    CHECK(records_from_lines(record_lines(all), &odd) == all);
    CHECK(odd == 0);
}

TEST_CASE("empire record: damaged lines are left out and the rest stays", "[sim][record][save]") {
    const std::vector<std::string> lines{"since 3",                   // of nobody
                                         "@0",                        // ...
                                         "since 3",                   //
                                         "3 1 2 3 4 5 6 7",           //
                                         "3 1 2 3 4 5 6 7",           // the same turn again
                                         "4 1 2 3 4 5 6",             // a number is missing
                                         "5 1 2 x 4 5 6 7",           // no number
                                         "6 1 2 3 4 5 6 9999999999",  // too large
                                         "7 -1 2 3 -4 5 6 7",         //
                                         "colonies 1 -2 3",           // below 0
                                         "war 55 1 1 1 1 1",          // no opponent
                                         "ships 4 5",                 //
                                         "planets 9 3 70000",         // no planet
                                         "planets 9 3",               //
                                         "later 1 2 3",               // of a newer program
                                         "",                          //
                                         "@13",                       // no empire
                                         "ships 1 1",                 //
                                         "@2",                        // the line of the beginning is gone
                                         "8 1 2 3 4 5 6 7"};
    std::size_t odd = 0;
    const EmpireRecords r = records_from_lines(lines, &odd);
    CHECK(odd == 12);
    REQUIRE(r[0].turns.size() == 2);
    CHECK(r[0].turns[1].income == -1);
    CHECK(r[0].founded == 0);
    CHECK(r[0].ships_scrapped == 5);
    CHECK(r[0].wars.empty());
    CHECK(r[0].planets == std::vector<std::uint16_t>{3, 9});
    CHECK(r[1].empty());
    CHECK(r[2].since == 8);
}

TEST_CASE("empire record: 350 turns of one person need about 15 KB of a save", "[sim][record][save]") {
    EmpireRecords all;
    begin_record(all[0], *game_at(0), kMe);
    for (int turn = 1; turn <= 350; ++turn) {
        auto s = game_at(turn);
        s->players.w16(kMe, 0xB2, 10 * turn);  // as large as in a long game
        s->players.w16(kMe, 0xAA, 12 * turn);
        s->players.w16(kMe, 0xAC, 14 * turn);
        s->players.w16(kMe, 0xA6, 2 * turn);
        s->players.w16(kMe, 0x3C, turn);
        s->players.w16(kMe, 0x3A, turn);
        note_turn(all[0], *s, kMe, 0);
    }
    std::size_t bytes = 0;
    for (const std::string& line : record_lines(all)) {
        bytes += line.size() + 1;
    }
    CAPTURE(bytes);
    CHECK(bytes < 15'000);
    CHECK(bytes > 8'000);
}
