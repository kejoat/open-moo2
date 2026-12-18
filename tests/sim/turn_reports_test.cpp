// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The reports after a turn (issue #225): choice of the news text entries, the draws and their order, the messages of
// risings, settlers and the warp beast. No game text: entries and R string numbers only.
#include "openmoo2/sim/turn_reports.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/sim/economy.hpp"

using namespace openmoo2::sim;

namespace {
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

TEST_CASE("messages: rising texts by reader") {
    const Message m = rising_message(7, 2, 5, 3);
    // the rebels' empire: it won (more rebels than losses) -> the first string with both numbers
    auto l = message_lines(m, 2);
    REQUIRE(l.size() == 1);
    CHECK(l[0].r_string == 105);
    CHECK(l[0].args.size() == 2);
    // the rebels lost: the second string
    l = message_lines(rising_message(7, 2, 3, 5), 2);
    CHECK(l[0].r_string == 106);
    // the owner, rebels won (lost < rebels), single and plural
    l = message_lines(rising_message(7, 2, 1, 0), 0);
    CHECK(l[0].r_string == 107);
    l = message_lines(m, 0);
    CHECK(l[0].r_string == 108);
    CHECK(l[0].args.size() == 3);
    // the owner suppressed them
    l = message_lines(rising_message(7, 2, 1, 1), 0);
    CHECK(l[0].r_string == 109);
    l = message_lines(rising_message(7, 2, 4, 4), 0);
    CHECK(l[0].r_string == 110);
}

TEST_CASE("messages: settlers arrived, blockade and population limit") {
    auto l = message_lines(settlers_message(9, 1, 0, false), 0);
    REQUIRE(l.size() == 1);
    CHECK(l[0].r_string == 97);
    l = message_lines(settlers_message(9, 3, 2, false), 0);
    REQUIRE(l.size() == 2);
    CHECK(l[0].r_string == 98);
    CHECK(l[1].r_string == 101);
    CHECK(l[1].append);
    l = message_lines(settlers_message(9, 3, 1, false), 0);
    CHECK(l[1].r_string == 100);
    l = message_lines(settlers_message(9, 3, 3, true), 0);
    REQUIRE(l.size() == 2);
    CHECK(l[1].r_string == 99);
}

TEST_CASE("messages: the warp beast and the officer trailer") {
    auto l = message_lines(beast_message(0xFFFF, 0, 0xFF, 0, false), 0);
    REQUIRE(l.size() == 1);
    CHECK(l[0].r_string == 114);
    l = message_lines(beast_message(12, 4, 3, 2, true), 0);
    REQUIRE(l.size() == 2);
    CHECK(l[0].r_string == 115);
    CHECK(l[1].r_string == 145);
    l = message_lines(beast_message(12, 4, 0xFF, 0, true), 0);
    CHECK(l.size() == 1);
    l = message_lines(beast_message(12, 4, 3, 0, false), 0);
    REQUIRE(l.size() == 1);
    CHECK(l[0].r_string == 116);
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
