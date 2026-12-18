// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The reports after a turn (issue #225): choice of the news text entries, the draws and their order, the messages of
// risings, settlers and the warp beast. No game text: entries and R string numbers only.
#include "openmoo2/sim/turn_reports.hpp"

#include <catch2/catch_test_macros.hpp>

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
}  // namespace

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
    const auto items = collect_news(ev, a);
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
    const auto items = collect_news(ev, r);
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
