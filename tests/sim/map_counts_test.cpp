// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the map of a campaign counts (#1814): the table, what it takes from the reports of a turn, and every condition
// that reads it or looks at the game as it is. Whole turns: tests/save/map_counts_game_test.cpp.
#include "openmoo2/sim/map_counts.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <vector>

#include "openmoo2/sim/espionage.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2::sim;
using Kind = ConditionKind;
using Count = MapCountKind;

namespace {

constexpr int kMonster = 11;  // an owner code of a game with 8 empires

MissionCondition is(Kind kind, int who, std::int64_t amount = 1) {
    MissionCondition c;
    c.kind = kind;
    c.who = who;
    c.amount = amount;
    return c;
}
MissionCondition with(MissionCondition c, int whom, int star = -1, int hull = -1) {
    c.whom = whom;
    c.star = star;
    c.hull = hull;
    return c;
}

// Three empires, six stars. Empire 0: colonies at the stars 0 (7 people, 4 units) and 1 (3 people), an outpost at 2.
// Ships of empire 0: a small and a large warship at star 4, a transport under way, one slot for each state that is no
// ship. A monster at star 5.
std::unique_ptr<TurnState> small_game() {
    auto s = std::make_unique<TurnState>();
    s->num_players = 3;
    s->num_stars = 6;
    s->num_colonies = 3;
    const auto colony = [&](int c, int star, int people, bool outpost) {
        s->colonies.w8(c, 0, 0);
        s->colonies.w16(c, 2, c);
        s->colonies.w8(c, 6, outpost ? 1 : 0);
        s->colonies.w8(c, 0x0A, people);
        s->colonies.w16(c, 0xE7, 5);  // food made and eaten
        s->colonies.w8(c, 0xEF, 5);
        s->planets.w8(c, 2, star);
    };
    colony(0, 0, 7, false);
    colony(1, 1, 3, false);
    colony(2, 2, 0, true);
    s->colonies.w16(0, 0x130, 3);
    s->colonies.w16(0, 0x132, 1);
    s->colonies.w8(1, 0x136 + 8, 1);
    s->colonies.w8(0, 0x136 + 9, 1);
    const auto ship = [&](int slot, int owner, int mode, int star, int kind, int hull) {
        s->ships.w8(slot, 0x63, owner);
        s->ships.w8(slot, 0x64, mode);
        s->ships.w16(slot, 0x65, star);
        s->ships.w8(slot, 0x11, kind);
        s->ships.w8(slot, 0x10, hull);
    };
    ship(0, 0, 0, 4, 0, 0);
    ship(1, 0, 0, 4, 0, 3);
    ship(2, 0, 1, 503, 2, 1);
    ship(3, 0, 5, 4, 0, 5);  // a free slot
    ship(4, 0, 6, 4, 0, 5);  // being built
    ship(5, 0, 7, 4, 0, 5);  // scrapped
    ship(6, 0, 8, 4, 0, 5);  // lost, its slot not yet free
    ship(7, kMonster, 0, 5, 0, 3);
    ship(8, 1, 0, 4, 0, 5);
    s->num_ships = 9;
    for (const int technology : {4, 9, 70}) {
        s->players.w8(0, 0x117 + technology, 3);
    }
    return s;
}

std::int64_t value(const TurnState& s, const MissionCondition& c, const MissionState& state = {}) {
    return condition_value(s, {}, state, c);
}
bool now(const TurnState& s, const MissionCondition& c, const MissionState& state = {}) {
    return holds(s, {}, state, c);
}
void effect(TurnState& s, const char* source, std::vector<std::int64_t> v) {
    s.effects.push_back({25, source, std::move(v)});
}

}  // namespace

TEST_CASE("map counts: the table keeps each combination once and in order", "[sim][mission][counts]") {
    MapCounts t;
    t.add(Count::ship_lost, 1, 0, 3);
    t.add(Count::battle_won, 0, 1, 14);
    t.add(Count::battle_won, 0, 1, 14);
    t.add(Count::battle_won, 0, 2, 14, 3);
    t.add(Count::ship_lost, 1, 0, -1);
    t.add(Count::spy_lost, -1);            // nobody
    t.add(Count::spy_lost, 0, -1, -1, 0);  // nothing
    REQUIRE(t.rows().size() == 4);
    CHECK(t.rows()[0] == MapCount{.kind = Count::battle_won, .who = 0, .whom = 1, .detail = 14, .n = 2});
    CHECK(t.sum(Count::battle_won, 0, -1) == 5);
    CHECK(t.sum(Count::battle_won, 0, 2) == 3);
    CHECK(t.sum(Count::battle_won, -1, 1) == 2);
    CHECK(t.sum(Count::battle_won, 0, -1, 13) == 0);
    CHECK(t.sum(Count::ship_lost, 1, -1) == 2);
    CHECK(t.sum(Count::ship_lost, 1, -1, -1, 3) == 1);  // warships of class 3 or larger
    CHECK(t.sum(Count::ship_lost, 1, -1, -1, 4) == 0);

    // The rows of a save: the same again, and none that a table cannot have.
    MapCounts back;
    for (const MapCount& row : t.rows()) {
        CHECK(back.take(row));
    }
    CHECK(back == t);
    CHECK_FALSE(back.take(t.rows().back()));   // twice
    CHECK_FALSE(back.take(t.rows().front()));  // out of its order
    const MapCount good{.kind = Count::theft, .who = 0, .whom = 1, .n = 1};
    for (const auto change :
         {+[](MapCount& r) { r.who = -1; }, +[](MapCount& r) { r.who = 31; }, +[](MapCount& r) { r.whom = 31; },
          +[](MapCount& r) { r.whom = -2; }, +[](MapCount& r) { r.detail = 70000; }, +[](MapCount& r) { r.n = 0; },
          +[](MapCount& r) { r.n = kHighestMapCount + 1; },
          +[](MapCount& r) { r.kind = static_cast<Count>(kMapCountKinds); }}) {
        MapCount bad = good;
        change(bad);
        CHECK_FALSE(back.take(bad));
    }
    CHECK(back.take(good));
}

TEST_CASE("map counts: a full table still counts every battle, and a number stays within its limit",
          "[sim][mission][counts]") {
    MapCounts t;
    std::int64_t fought = 0;
    for (int winner = 0; winner < 13; ++winner) {
        for (int loser = 0; loser < 13; ++loser) {
            for (int star = 0; star < 100; ++star) {
                t.add(Count::battle_won, winner, loser, star);
                ++fought;
            }
        }
    }
    CHECK(fought > static_cast<std::int64_t>(kMostMapCounts));
    CHECK(t.rows().size() <= kMostMapCounts + kSpareMapCounts);
    CHECK(t.sum(Count::battle_won, -1, -1) == fought);
    t.add(Count::hungry_turn, 1);
    CHECK(t.sum(Count::hungry_turn, 1, -1) == 1);
    t.add(Count::hungry_turn, 1, -1, -1, kHighestMapCount);
    t.add(Count::hungry_turn, 1, -1, -1, INT64_MAX);
    CHECK(t.sum(Count::hungry_turn, 1, -1) == kHighestMapCount);
}

TEST_CASE("map counts: what a turn reports is counted once, for the right side", "[sim][mission][counts]") {
    const auto s = small_game();
    const auto counted = [&] {
        MapCounts t;
        count_turn(*s, t);
        s->effects.clear();
        return t;
    };
    const auto spies = [](EspEffectKind kind, std::vector<std::int64_t> rest) {
        rest.insert(rest.begin(), static_cast<std::int64_t>(kind));
        return rest;
    };
    // A theft of empire 2 at empire 0, for which empire 1 is blamed: two news, one theft. A sabotage is none.
    effect(*s, "espionage", spies(EspEffectKind::news, {1, 2, 0, 0, 1, 0, 40, 0}));
    effect(*s, "espionage", spies(EspEffectKind::news, {2, 0, 0, 0, 1, 0, 40, 0}));
    effect(*s, "espionage", spies(EspEffectKind::news, {1, 2, 0, 1, 1, 0, 12, 7}));
    MapCounts t = counted();
    CHECK(t.rows() == std::vector{MapCount{.kind = Count::theft, .who = 2, .whom = 0, .n = 1}});
    // Empire 1 loses a spy at empire 0; empire 0 loses three guards; a leader of empire 0 catches one of empire 2.
    effect(*s, "espionage", spies(EspEffectKind::message, {1, 0x0A, 0, 0, 0}));
    effect(*s, "espionage", spies(EspEffectKind::message, {0, 0x0B, 0, 3, 0}));
    effect(*s, "espionage", spies(EspEffectKind::message_leader, {0, 0x0F, 2, 0, 5, 0}));
    effect(*s, "espionage", spies(EspEffectKind::message_leader, {2, 0x0F, 2, 0, 5, 0}));
    t = counted();
    CHECK(t.sum(Count::spy_lost, 0, -1) == 3);
    CHECK(t.sum(Count::spy_lost, 1, -1) == 1);
    CHECK(t.sum(Count::spy_lost, 2, -1) == 1);
    CHECK(t.sum(Count::spy_caught, 0, -1) == 2);
    CHECK(t.sum(Count::spy_caught, -1, -1) == 2);
    // Two hungry colonies of one empire are one hungry turn; one that lacks only industry is none.
    push_message(*s, 0, colony_message(ColonyNote::starvation, 0).b(4, 2).b(5, 0));
    push_message(*s, 0, colony_message(ColonyNote::starvation, 1).b(4, 1).b(5, 3));
    push_message(*s, 1, colony_message(ColonyNote::starvation, 2).b(4, 0).b(5, 3));
    push_message(*s, 2, colony_message(ColonyNote::plague, 2).b(4, 1));
    t = counted();
    CHECK(t.rows() == std::vector{MapCount{.kind = Count::hungry_turn, .who = 0, .n = 1}});
    // What the turn reports for the counts alone; a broken one and those of others are passed over.
    effect(*s, kMapCountEffect, {static_cast<std::int64_t>(Count::colony_lost), 1, 0, -1});
    effect(*s, kMapCountEffect, {static_cast<std::int64_t>(Count::colony_lost)});
    effect(*s, "battles", {1, 0, 1, 4, -1, 1});
    effect(*s, "espionage", {});
    t = counted();
    CHECK(t.rows() == std::vector{MapCount{.kind = Count::colony_lost, .who = 1, .whom = 0, .n = 1}});
}

TEST_CASE("map counts: the conditions on what has happened", "[sim][mission][counts]") {
    const auto s = small_game();
    MissionState state;
    MapCounts& t = state.counts;
    t.add(Count::battle_won, 0, 1, 4, 2);  // empire 0 beats empire 1 twice at star 4
    t.add(Count::battle_won, 1, 0, 3);     // and is beaten once at star 3
    t.add(Count::battle_won, 0, kMonster, 5);
    t.add(Count::battle_drawn, 1, 0, 4);
    t.add(Count::ship_lost, 1, 0, 2, 3);
    t.add(Count::ship_lost, 1, 0, -1);
    t.add(Count::ship_lost, kMonster, 0, 3);
    t.add(Count::ship_lost, 0, 1, 0);
    t.add(Count::ship_lost, 0, -1, 4);  // in flight, to nobody
    t.add(Count::colony_lost, 0, 1);
    t.add(Count::theft, 1, 0, -1, 2);
    t.add(Count::spy_lost, 0);
    t.add(Count::spy_caught, 0, -1, -1, 4);
    t.add(Count::hungry_turn, 0, -1, -1, 6);
    const auto n = [&](const MissionCondition& c) { return value(*s, c, state); };
    CHECK(n(is(Kind::battle_won, 0)) == 3);
    CHECK(n(with(is(Kind::battle_won, 0), 1)) == 2);
    CHECK(n(with(is(Kind::battle_won, 0), 1, 3)) == 0);
    CHECK(n(with(is(Kind::battle_won, 0), -1, 5)) == 1);
    CHECK(n(is(Kind::battle_lost, 0)) == 1);
    CHECK(n(is(Kind::battle_lost, 1)) == 2);
    CHECK(n(is(Kind::battle_fought, 0)) == 5);
    CHECK(n(with(is(Kind::battle_fought, 0), 1, 4)) == 3);
    CHECK(n(is(Kind::battle_fought, 1)) == 4);
    CHECK(n(is(Kind::ships_destroyed, 0)) == 5);
    CHECK(n(with(is(Kind::ships_destroyed, 0), 1)) == 4);
    CHECK(n(with(is(Kind::ships_destroyed, 0), 1, -1, 1)) == 3);
    CHECK(n(is(Kind::ships_lost, 0)) == 2);
    CHECK(n(with(is(Kind::ships_lost, 0), 1)) == 1);
    CHECK(n(with(is(Kind::ships_lost, 0), -1, -1, 3)) == 1);
    CHECK(n(is(Kind::colonies_lost, 0)) == 1);
    CHECK(n(is(Kind::colonies_lost, 1)) == 0);
    CHECK(n(is(Kind::thefts, 1)) == 2);
    CHECK(n(with(is(Kind::thefts, 1), 2)) == 0);
    CHECK(n(is(Kind::spies_lost, 0)) == 1);
    CHECK(n(is(Kind::spies_caught, 0)) == 4);
    CHECK(n(is(Kind::hungry_turns, 0)) == 6);
    CHECK(now(*s, is(Kind::hungry_turns, 0, 6), state));
    CHECK_FALSE(now(*s, is(Kind::hungry_turns, 0, 7), state));
    CHECK_FALSE(now(*s, is(Kind::hungry_turns, 9, 1), state));  // no such empire
    for (int k = 0; k <= static_cast<int>(Kind::guard_gone); ++k) {
        const auto kind = static_cast<Kind>(k);
        const bool table = kind >= Kind::battle_won && kind <= Kind::hungry_turns;
        CHECK(counts_from_start(kind) == table);
        CHECK((counts_up(kind) || !table));
        CHECK((!table || value(*s, is(kind, 0)) == 0));
    }
}

TEST_CASE("map counts: the conditions on what there is", "[sim][mission][counts]") {
    const auto s = small_game();
    CHECK(value(*s, is(Kind::technologies, 0)) == 3);
    CHECK(value(*s, is(Kind::ships, 0)) == 3);  // not the free slot, the ones being built, scrapped or lost
    CHECK(value(*s, with(is(Kind::ships, 0), -1, -1, 0)) == 2);
    CHECK(value(*s, with(is(Kind::ships, 0), -1, -1, 3)) == 1);
    CHECK(value(*s, is(Kind::ships_moving, 0)) == 1);
    CHECK(value(*s, is(Kind::ships_moving, 1)) == 0);
    CHECK(value(*s, is(Kind::troops_at, 0)) == 4);
    CHECK(value(*s, with(is(Kind::troops_at, 0), -1, 1)) == 0);
    CHECK(value(*s, with(is(Kind::colonies, 0), -1, 1)) == 1);
    CHECK(value(*s, with(is(Kind::colonies, 0), -1, 2)) == 0);  // an outpost
    CHECK(value(*s, with(is(Kind::population, 0), -1, 0)) == 7);
    CHECK(value(*s, is(Kind::population, 0)) == 10);
    // One building or a better one: colonies are counted, not buildings.
    MissionCondition base = is(Kind::building, 0, 2);
    base.number = 8;
    CHECK(value(*s, base) == 1);
    base.also = {9, 41};
    CHECK(now(*s, base));
    s->colonies.w8(0, 0x136 + 8, 1);
    CHECK(value(*s, base) == 2);
    // Every colony makes its food; the outpost eats nothing.
    s->colonies.w16(2, 0xE7, 0);
    CHECK(now(*s, is(Kind::self_fed, 0)));
    s->colonies.w16(1, 0xE7, 4);
    CHECK_FALSE(now(*s, is(Kind::self_fed, 0)));
    CHECK_FALSE(now(*s, is(Kind::self_fed, 2)));  // no colony at all
    // The guard: a monster in orbit, not one that flies by.
    const MissionCondition guard = with(is(Kind::guard_gone, -1), -1, 5);
    CHECK_FALSE(now(*s, guard));
    CHECK(now(*s, with(is(Kind::guard_gone, -1), -1, 4)));
    CHECK_FALSE(now(*s, with(is(Kind::guard_gone, -1), -1, 40)));  // no such star
    s->ships.w8(7, 0x64, 1);
    CHECK(now(*s, guard));
}

TEST_CASE("map counts: at least so many of these", "[sim][mission][counts]") {
    const auto s = small_game();
    MissionCondition two;
    two.kind = Kind::some;
    two.amount = 2;
    two.parts = {is(Kind::population, 0, 10), is(Kind::ships, 0, 9), is(Kind::technologies, 0, 3)};
    CHECK(value(*s, two) == 2);
    CHECK(now(*s, two));
    two.amount = 3;
    CHECK_FALSE(now(*s, two));
    CHECK(counts_up(Kind::some));
}

TEST_CASE("map counts: per cent of the start, and what came since", "[sim][mission][counts]") {
    const auto s = small_game();
    Mission m;
    MissionCondition people = is(Kind::population, 0);  // as campaign::make_mission makes them
    MissionCondition technologies = is(Kind::technologies, 0);
    m.bases = {people, technologies};
    // The start is the map as its author has made it: what `at_start` gives belongs to it.
    m.at_start.push_back({.kind = CampaignOrderKind::reveal_star, .who = 0, .star = 1});
    people.of_start = true;
    people.base = 0;
    people.amount = 75;
    technologies.since_start = true;
    technologies.base = 1;
    technologies.amount = 2;
    m.goals.push_back({.when = technologies});
    MissionState state = start_mission(m, {});
    CHECK(state.bases == std::vector<std::int64_t>{0, 0});
    CHECK(fits_mission(m, state));
    (void)begin_mission(*s, m, state);
    CHECK(state.bases == std::vector<std::int64_t>{10, 3});
    CHECK(condition_amount(state, people) == 8);  // 7.5, rounded up
    s->colonies.w8(0, 0x0A, 5);
    CHECK(holds(*s, m, state, people));  // 8 people
    s->colonies.w8(0, 0x0A, 4);
    CHECK_FALSE(holds(*s, m, state, people));
    CHECK(condition_value(*s, m, state, technologies) == 0);
    s->players.w8(0, 0x117 + 71, 3);
    CHECK(condition_value(*s, m, state, technologies) == 1);
    CHECK_FALSE(holds(*s, m, state, technologies));
    s->players.w8(0, 0x117 + 72, 3);
    CHECK(holds(*s, m, state, technologies));
    ++s->stardate;
    (void)evaluate_mission(*s, m, state);
    CHECK(state.result == kMissionWon);
    state.bases.pop_back();
    CHECK_FALSE(fits_mission(m, state));
}

TEST_CASE("map counts: the evaluation counts the turn before it judges", "[sim][mission][counts]") {
    const auto s = small_game();
    Mission m;
    m.counts = true;
    m.goals.push_back({.when = is(Kind::battle_won, 0, 2)});
    m.failures.push_back({.when = is(Kind::ships_lost, 0, 3)});
    MissionState state = start_mission(m, {});
    (void)begin_mission(*s, m, state);
    const auto turn = [&](Count kind, int who, int whom) {
        effect(*s, kMapCountEffect, {static_cast<std::int64_t>(kind), who, whom, 0});
        ++s->stardate;
        (void)evaluate_mission(*s, m, state);
        s->effects.clear();
    };
    turn(Count::battle_won, 0, 1);
    turn(Count::ship_lost, 0, 1);
    CHECK(state.result.empty());
    turn(Count::battle_won, 0, 1);
    CHECK(state.result == kMissionWon);
    const MapCounts end = state.counts;
    turn(Count::battle_won, 0, 1);  // after the end nothing is counted
    CHECK(state.counts == end);
}

TEST_CASE("map counts: a map that asks for no count counts nothing", "[sim][mission][counts]") {
    const auto s = small_game();
    for (const bool asks : {false, true}) {
        Mission m;
        m.counts = asks;
        m.goals.push_back({.when = is(Kind::treasury, 0, 900)});
        MissionState state = start_mission(m, {});
        effect(*s, kMapCountEffect, {static_cast<std::int64_t>(Count::battle_won), 0, 1, 4});
        push_message(*s, 0, colony_message(ColonyNote::starvation, 0).b(4, 2));
        ++s->stardate;
        (void)evaluate_mission(*s, m, state);
        s->effects.clear();
        CHECK(state.counts.rows().empty() == !asks);
    }
}

TEST_CASE("map counts: twice as many as nothing is one", "[sim][mission][counts]") {
    const auto s = small_game();
    MissionCondition c = with(is(Kind::colonies, 0, 200), -1, 4);  // no colony at star 4
    Mission m;
    m.bases = {with(is(Kind::colonies, 0), -1, 4)};
    c.of_start = true;
    c.base = 0;
    m.failures.push_back({.when = c});
    MissionState state = start_mission(m, {});
    (void)begin_mission(*s, m, state);
    CHECK(state.bases == std::vector<std::int64_t>{0});
    CHECK(condition_amount(state, c) == 1);
    ++s->stardate;
    (void)evaluate_mission(*s, m, state);
    CHECK(state.result.empty());
    s->planets.w8(1, 2, 4);  // now there is one
    CHECK(holds(*s, m, state, c));
}
