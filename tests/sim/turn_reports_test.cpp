// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The reports after a turn (issue #225): choice of the news text entries, the draws and their order, the messages of
// risings, settlers and the warp beast. No game text: entries and R string numbers only.
#include "openmoo2/sim/turn_reports.hpp"

#include <catch2/catch_test_macros.hpp>
#include <utility>
#include <vector>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2::sim;

namespace {
// Fills one report slot.
void set_slot(RecordTable& t, int k, int state, int subject, int timer, int target, int a, int b) {
    t.w8(k, 0, subject);
    t.w8(k, 1, state);
    t.w8(k, 2, timer);
    t.w16(k, 3, target);
    t.w16(k, 5, a);
    t.w16(k, 7, b);
}
// Two planets: planet 3 belongs to star 9, colony 4, richness 2; planet 5 to star 11, colony 6, richness 0.
const RecordTable& planets() {
    static const RecordTable t = [] {
        RecordTable r{kPlanetRecord, kPlanetSlotCount};
        r.w16(3, 0, 4);
        r.w8(3, 2, 9);
        r.w8(3, 10, 2);
        r.w16(5, 0, 6);
        r.w8(5, 2, 11);
        r.w8(5, 10, 0);
        return r;
    }();
    return t;
}
// The arguments of a story report.
StoryArgs args(int kind, int state, int subject, int timer, int target, int a, int b) {
    return story_args(kind, state, subject, timer, target, a, b, planets());
}
}  // namespace

TEST_CASE("story args: the values each kind hands to its placeholders") {
    // tech gift: target = technology, a = second technology
    CHECK(args(0, 6, 2, 0, 41, 0, 0).tech1 == 41);
    CHECK(args(0, 6, 2, 0, 41, 77, 0).tech2 == 77);
    // climate change: the colony of the planet
    CHECK(args(1, 6, 2, 0, 3, 0, 0).colony == 4);
    CHECK(!args(1, 6, 2, 0, 400, 0, 0).colony);
    // comet: colony = target, years = timer, percent = (b - a) * 100 / b
    const StoryArgs comet = args(2, 4, 2, 7, 4, 30, 120);
    CHECK(comet.colony == 4);
    CHECK(comet.n1 == 7);
    CHECK(comet.n2 == 75);
    CHECK(!args(2, 4, 2, 7, 4, 0, 0).n2);  // no division by zero
    // virus: field = a, lost points = target
    CHECK(args(3, 6, 2, 0, 1234, 9, 0).field == 9);
    CHECK(args(3, 6, 2, 0, 1234, 9, 0).n1 == 1234);
    // diplomacy kinds: the second empire is the target
    CHECK(args(4, 6, 2, 0, 5, 0, 0).second == 5);
    CHECK(args(5, 6, 2, 0, 5, 0, 0).second == 5);
    CHECK(args(34, 6, 2, 0, 5, 0, 0).second == 5);
    // treasury gift: the amount is the target, read as a signed 16-bit number
    CHECK(args(6, 6, 2, 0, 777, 0, 0).n1 == 777);
    CHECK(args(6, 6, 2, 0, 0xFFFE, 0, 0).n1 == -2);
    // earthquake: colonists a and buildings b; without casualties the first number is the buildings
    const StoryArgs quake = args(7, 6, 2, 0, 4, 3, 8);
    CHECK((quake.n1 == 3 && quake.n2 == 8 && quake.colony == 4));
    CHECK(args(7, 6, 2, 0, 4, 0, 8).n1 == 8);
    // ship explosion: the officer only when one died
    CHECK(args(8, 6, 2, 0, 0, 5, 0).leader_record == 5);
    CHECK(!args(8, 6, 2, 0, 0, -1, 0).leader_record);
    // industrial accident, mineral depletion, deposit: the star of the planet, the richness of the planet
    CHECK(args(10, 6, 2, 0, 3, 0, 0).star == 9);
    CHECK((args(11, 6, 2, 0, 3, 0, 0).star == 9 && args(11, 6, 2, 0, 3, 0, 0).n1 == 2));
    CHECK(args(12, 6, 2, 0, 5, 0, 0).n1 == 0);
    // pirates, pirate raid: the target is the star itself, the raid's amount is a
    CHECK(args(14, 6, 2, 0, 12, 0, 0).star == 12);
    const StoryArgs raid = args(15, 6, 2, 0, 12, 300, 0);
    CHECK((raid.star == 12 && raid.n1 == 300));
    // plague: colony = target, number = a; boom: colony
    CHECK((args(16, 4, 2, 9, 4, 6, 0).colony == 4 && args(16, 4, 2, 9, 4, 6, 0).n1 == 6));
    CHECK(args(17, 6, 2, 0, 4, 0, 0).colony == 4);
    // research breakthrough: the field is the target
    CHECK(args(18, 6, 2, 0, 13, 0, 0).field == 13);
    // monsters: the star of the planet they attack (only while running)
    CHECK(args(21, 4, 2, 0, 5, 0, 0).star == 11);
    CHECK(!args(21, 5, 2, 0, 5, 0, 0).star);
    // supernova: star = target, years = timer, research still needed = a
    const StoryArgs nova = args(24, 4, 2, 6, 12, 40, 0);
    CHECK((nova.star == 12 && nova.n1 == 6 && nova.n2 == 40));
    CHECK(args(25, 6, 2, 0, 12, 0, 0).star == 12);
    // wormhole: number = target, star = a
    const StoryArgs worm = args(28, 6, 2, 0, 7, 12, 0);
    CHECK((worm.n1 == 7 && worm.star == 12));
    CHECK(args(30, 6, 2, 0, 5, 1, 0).n1 == 5);
    // the subject is the slot's byte, sign-extended
    CHECK(args(29, 6, -1, 0, 0, 0, 0).subject == -1);
}

TEST_CASE("news: story entry is 4 x (kind + 2) + variant") {
    CHECK(news_story_entry(6, 0) == 32);
    CHECK(news_story_entry(9, 3) == 47);
}

TEST_CASE("news: variants of the kinds with a state") {
    const auto none = [] { return 0; };
    CHECK(news_variant(9, 6, 0, none) == 3);
    CHECK(news_variant(9, 5, 0, none) == 2);
    CHECK(news_variant(9, 4, 0, none) == -1);
    CHECK(news_variant(2, 4, 0, none) == -1);
    CHECK(news_variant(2, 4, 5, none) == 1);
    CHECK(news_variant(2, 5, 0, none) == 2);
    CHECK(news_variant(2, 5, 1, none) == 3);
    CHECK(news_variant(13, 6, 0, none) == -1);
    CHECK(news_variant(30, 6, 9, none) == 3);
    CHECK(news_variant(31, 6, 2, none) == 2);
    CHECK(news_variant(32, 6, 0, [] { return 2; }) == 2);
    CHECK(news_variant(21, 5, -1, none) == 2);
    CHECK(news_variant(21, 5, 3, none) == 1);
    // The fifth roaming monster is told when it comes and when it attacks a star; the original says nothing about its
    // end, whoever beat it (#998; oracle 2026-12-24: 10 of 10 ends without a story, the four others have one).
    CHECK(news_variant(23, 6, -1, none) == 0);
    CHECK(news_variant(23, 4, -1, none) == 3);
    for (const int beaten_by : {-1, 0, 1, 3, 40}) {
        CHECK(news_variant(23, 5, beaten_by, none) == -1);
        CHECK(news_variant(22, 5, beaten_by, none) == (beaten_by == -1 ? 2 : 1));
        CHECK(news_variant(23, 5, beaten_by, none, true) == (beaten_by == -1 ? 2 : 1));  // with the repair
    }
}

TEST_CASE("news: the end of the fifth monster is silent and draws nothing") {
    RecordTable ev{kEventRecord, kEventSlotCount};
    set_slot(ev, 23, 5, 0xFF, 0, 0xFFFF, 1, 0);
    Rng r{1U};
    CHECK(collect_news(ev, planets(), r).empty());
    CHECK(r.seed() == 1U);
    // fix.events.monster_end_told: the story "beaten", with the draw of its opening line.
    const auto told = collect_news(ev, planets(), r, true, true);
    REQUIRE(told.size() == 1);
    CHECK(told[0].story_entry == news_story_entry(23, 1));
    CHECK(r.seed() != 1U);
}

TEST_CASE("news: slot order, intro entries and the draws") {
    RecordTable ev{kEventRecord, kEventSlotCount};
    set_slot(ev, 6, 6, 0xFF, 0, 777, 0, 0);
    set_slot(ev, 9, 6, 0xFF, 0, 0xFFFF, 0, 0);
    set_slot(ev, 12, 1, 0xFF, 0, 88, 0, 0);  // state 1: no announcement
    set_slot(ev, 32, 6, 1, 0, 0xFFFF, 0, 0);
    Rng a{12345U};
    Rng b = a;
    const auto items = collect_news(ev, planets(), a);
    REQUIRE(items.size() == 3);
    // Without the broadcast no opening line is drawn: only the variant of kind 32 (settings switch, #259).
    RecordTable quiet_events = ev;
    Rng quiet = b;
    Rng one_draw = b;
    (void)collect_news(quiet_events, planets(), quiet, false);
    (void)one_draw.rnd(4);
    CHECK(quiet.seed() == one_draw.seed());
    CHECK(items[0].kind == 6);
    CHECK(items[1].kind == 9);
    CHECK(items[2].kind == 32);
    // draws in the original's order: kind 6 and 9 draw only the intro pick, kind 32 first the variant, then the pick
    const int p0 = static_cast<int>(b.rnd(4)) - 1;
    const int p1 = static_cast<int>(b.rnd(4)) - 1;
    const int v2 = static_cast<int>(b.rnd(4)) - 1;
    const int p2 = static_cast<int>(b.rnd(4)) - 1;
    CHECK(items[0].intro_entry == p0);
    CHECK(items[1].intro_entry == 4 + p1);
    CHECK(items[2].variant == v2);
    CHECK(items[2].story_entry == news_story_entry(32, v2));
    CHECK(items[2].intro_entry == 4 + p2);
    CHECK(a.seed() == b.seed());
}

TEST_CASE("news: a monster's told target is cleared, a quiet running monster says nothing") {
    RecordTable ev{kEventRecord, kEventSlotCount};
    set_slot(ev, 20, 4, 0xFF, 0, 5, 0, 0);
    set_slot(ev, 21, 4, 0xFF, 0, 0xFFFF, 0, 0);
    Rng r{1U};
    const auto items = collect_news(ev, planets(), r);
    REQUIRE(items.size() == 1);
    CHECK(items[0].kind == 20);
    CHECK(items[0].variant == 3);
    CHECK(ev.u16(20, 3) == 0xFFFF);
}

TEST_CASE("messages: a record travels through the turn's effects") {
    TurnState ts;
    ts.step = 31;
    const Message m = make_message(MessageKind::colony_lost).w(2, 300).w(4, 2).w(6, -1).b(8, 1);
    push_message(ts, 3, m);
    REQUIRE(ts.effects.size() == 1);
    const auto back = message_of(ts.effects[0]);
    REQUIRE(back.has_value());
    CHECK(back->first == 3);
    CHECK(back->second == m);
    CHECK_FALSE(message_of({31, "deficit", {1, 2, 3}}).has_value());
}

TEST_CASE("messages: the mark of a finished refit reaches the queue (#933)", "[sim][turn]") {
    // With the original's tables the record is the original's: planet in byte 2, mark in byte 8, nothing else.
    const auto sent = [](const Message& m) {
        TurnState ts;
        push_message(ts, 0, m);
        const auto back = message_of(ts.effects.at(0));
        REQUIRE(back.has_value());
        return back->second;
    };
    const Message built = colony_message(ColonyNote::produced, 10).w(4, -105).w(6, -1);
    Message refit = built;
    refit.b(8, 1);
    CHECK(sent(refit) == refit);
    CHECK(sent(built).u8(8) == 0);
}

TEST_CASE("messages: which kinds open the summary") {
    const auto opens = [](MessageKind k, bool quiet) {
        return message_opens_summary(make_message(k).b(3, 1), 0, quiet);
    };
    CHECK(opens(MessageKind::treasury, true));
    CHECK(opens(MessageKind::colony_lost, true));
    CHECK(opens(MessageKind::election_war, true));  // nothing else tells of that war (#2326)
    CHECK_FALSE(opens(MessageKind::flux, false));
    CHECK_FALSE(opens(MessageKind::anomaly, false));
    CHECK(opens(MessageKind::treaty, false));
    CHECK_FALSE(message_opens_summary(make_message(MessageKind::treaty).b(3, 2), 2, false));  // the viewer's own
    CHECK(opens(MessageKind::monster_born, false));
    CHECK_FALSE(opens(MessageKind::monster_born, true));
    CHECK_FALSE(message_opens_summary(colony_message(ColonyNote::plague, 1), 0, false));
    CHECK(message_opens_summary(colony_message(ColonyNote::no_room, 1), 0, false));
    CHECK(message_opens_summary(colony_message(ColonyNote::starvation, 1), 0, true));
    CHECK_FALSE(message_opens_summary(colony_message(ColonyNote::produced, 1), 0, true));
}

TEST_CASE("messages: what had to go for want of money is serious only with the repair (#866)") {
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        for (const Message& m : {make_message(MessageKind::ship_scrapped), make_message(MessageKind::leader_dismissed),
                                 colony_message(ColonyNote::scrapped, 1)}) {
            CHECK(message_opens_summary(m, 0, true, repaired) == repaired);
            CHECK(message_opens_summary(m, 0, false, repaired));
        }
        CHECK_FALSE(message_opens_summary(colony_message(ColonyNote::produced, 1), 0, true, repaired));
        CHECK(message_opens_summary(make_message(MessageKind::treasury), 0, true, repaired));
    }
}

TEST_CASE("messages: when the summary opens by itself, and the byte round trip") {
    CHECK(message_opens_summary(rising_message(1, 1, 1, 1), 0, true));
    CHECK_FALSE(message_opens_summary(settlers_message(1, 1, 0, false), 0, true));
    CHECK(message_opens_summary(settlers_message(1, 1, 0, false), 0, false));
    CHECK(message_opens_summary(beast_message(3, 1, 0xFF, 0, true), 0, true));
    CHECK_FALSE(message_opens_summary(beast_message(3, 1, 0xFF, 0, false), 0, true));
    const Message m = beast_message(0x123, 9, 4, 1, true);
    CHECK(message_from_bytes(message_bytes(m)) == m);
}

TEST_CASE("messages: the wave notice comes the turn after the launch, the room only for an own star") {
    RecordTable ships{0x81, 3};
    RecordTable stars{0x71, 4};
    const auto invader = [&ships](int s, int star, int way) {
        ships.w8(s, 0x63, 8);
        ships.w8(s, 0x64, 1);
        ships.w16(s, 0x65, 500 + star);
        ships.w8(s, 0x6D, way);
    };
    invader(0, 1, 4);
    invader(2, 3, 9);  // the longest way decides
    stars.w8(3, 0x38, 1 << 2);
    Rng rng{1};
    CHECK_FALSE(invader_notice(kLayout8, ships, 3, stars, 35010, 35010, 2, rng).has_value());
    CHECK_FALSE(invader_notice(kLayout8, ships, 3, stars, 35012, 35010, 2, rng).has_value());
    const auto other = invader_notice(kLayout8, ships, 3, stars, 35011, 35010, 0, rng);
    REQUIRE(other.has_value());
    CHECK_FALSE(other->room);
    CHECK(rng.seed() == 1);  // no draw for an empire the wave does not head for
    int rooms = 0;
    for (std::uint32_t seed = 1; seed <= 400; ++seed) {
        Rng r{seed * 7919};
        const auto late = invader_notice(kLayout8, ships, 3, stars, 35011, 35010, 2, r);
        Rng r2{seed * 7919};
        const auto early = invader_notice(kLayout8, ships, 3, stars, 34001, 34000, 2, r2);
        REQUIRE(late.has_value());
        REQUIRE(early.has_value());
        REQUIRE(late->room == early->room);
        if (late->room) {
            ++rooms;
            CHECK(late->line >= 4);
            CHECK(late->line <= 7);
            CHECK(early->line == late->line - 4);
        }
    }
    CHECK(rooms > 110);  // four of ten
    CHECK(rooms < 210);
}

TEST_CASE("news: the ranking lists the living empires, the best first, at most six", "[news]") {
    constexpr int kEliminated = 0x24, kPopulation = 0xA6, kKnownCost = 0x224, kContact = 0x584;
    constexpr int kProduction = 0, kPeople = 1, kTechnology = 2, kFleet = 3;
    EconomyRules economy;
    economy.building_cost[1] = 60;
    economy.building_cost[2] = 200;
    TurnState ts;
    ts.num_players = 8;
    const std::vector<int> people{12, 20, 40, 23, 15, 21, 20, 18};
    for (int p = 0; p < ts.num_players; ++p) {
        ts.players.w16(p, kPopulation, people[static_cast<std::size_t>(p)]);
    }
    // Of the empires 1 and 6 with 20 each the lower number comes first; the seventh and eighth are not told.
    CHECK(news_ranking(ts, economy, kPeople) == std::vector<int>{2, 3, 5, 1, 6, 7});
    // Nobody is left out because the viewer has not met him.
    REQUIRE(ts.players.u8_of(0, kContact, 2) == 0);
    // An empire that is gone does not count; with fewer than six all are told.
    for (const int gone : {2, 5, 7}) {
        ts.players.w8(gone, kEliminated, 1);
    }
    CHECK(news_ranking(ts, economy, kPeople) == std::vector<int>{3, 1, 6, 4, 0});
    CHECK(news_ranking(ts, economy, 4).empty());  // no such list
    CHECK(news_ranking(ts, economy, -1).empty());

    ts.players.w32(4, kKnownCost, 70'000);
    ts.players.w32(6, kKnownCost, 900);
    CHECK(news_ranking(ts, economy, kTechnology) == std::vector<int>{4, 6, 0, 1, 3});

    // The cost of the buildings; an outpost (state byte) counts nothing.
    ts.num_colonies = 3;
    for (int c = 0; c < ts.num_colonies; ++c) {
        ts.colonies.w8(c, 0, c);
    }
    ts.colonies.w8(0, 0x136 + 1, 1);
    ts.colonies.w8(1, 0x136 + 2, 1);
    ts.colonies.w8(2, 0, 3);
    ts.colonies.w8(2, 6, 1);
    ts.colonies.w8(2, 0x136 + 2, 1);
    CHECK(news_ranking(ts, economy, kProduction) == std::vector<int>{1, 0, 3, 4, 6});

    // Ships by size class + 1: two of class 0 count as much as one of class 1. A ship ordered to leave does not count.
    ts.num_ships = 5;
    const auto ship = [&ts](int s, int owner, int size, int mode) {
        ts.ships.w8(s, 0x63, owner);
        ts.ships.w8(s, 0x10, size);
        ts.ships.w8(s, 0x64, mode);
    };
    ship(0, 6, 0, 0);
    ship(1, 6, 0, 1);
    ship(2, 0, 1, 0);
    ship(3, 4, 5, 2);
    ship(4, 3, 2, 0);
    CHECK(news_ranking(ts, economy, kFleet) == std::vector<int>{3, 0, 6, 1, 4});
}

TEST_CASE("news: the ranking knows all of 13 empires", "[news]") {
    TurnState ts;
    ts.players = RecordTable(wide::kPlayer, wide::kSlots);
    ts.num_players = wide::kSlots;
    for (int p = 0; p < ts.num_players; ++p) {
        ts.players.w16(p, 0xA6, 10 + p);
    }
    CHECK(news_ranking(ts, EconomyRules{}, 1) == std::vector<int>{12, 11, 10, 9, 8, 7});
}
