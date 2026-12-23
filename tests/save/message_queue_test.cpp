// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The message queue of a save (docs/re/turn-reports.md section 4). Synthetic data only.
#include "openmoo2/save/message_queue.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/sim/turn_reports.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {

// A save whose message lists have the given capacity.
save::SaveFile save_with_lists(int empires, int capacity) {
    save::Bytes b = test::synthetic_save_bytes(7);
    for (int e = 0; e < 8; ++e) {
        const auto i = static_cast<std::size_t>(e);
        b[save::kMessageFirstOffset + i] = static_cast<std::uint8_t>(e < empires ? e * capacity : 0);
        b[save::kMessageCapacityOffset + i] = static_cast<std::uint8_t>(e < empires ? capacity : 0);
        b[save::kMessageCountOffset + i] = 0;
    }
    auto parsed = save::parse_save(b, "s.gam");
    REQUIRE(parsed.has_value());
    return std::move(*parsed);
}

// The queued messages of an empire.
std::vector<sim::Message> read(const save::SaveFile& s, int empire) {
    std::vector<sim::Message> out;
    for (const sim::MessageRecord& record : save::queued_messages(s, empire)) {
        out.push_back(sim::message_from_bytes(record));
    }
    return out;
}

// A numbered colony message.
sim::Message numbered(int n, int priority = 0) {
    sim::Message m = sim::colony_message(sim::ColonyNote::produced, n);
    m.priority = priority;
    return m;
}

}  // namespace

TEST_CASE("turn messages: every empire reads its own records back in order", "[save][messages]") {
    save::SaveFile s = save_with_lists(5, 20);
    const std::vector<std::pair<int, sim::Message>> sent{{0, numbered(1)}, {4, numbered(2)}, {0, numbered(3)}};
    save::write_queued_messages(s, sent);
    CHECK(read(s, 0) == std::vector<sim::Message>{numbered(1), numbered(3)});
    CHECK(read(s, 4) == std::vector<sim::Message>{numbered(2)});
    CHECK(read(s, 1).empty());
    CHECK(read(s, -1).empty());
    CHECK(read(s, 8).empty());

    CHECK_FALSE(save::messages_shown(s, 0));
    save::set_messages_shown(s, 0);
    CHECK(save::messages_shown(s, 0));
    CHECK_FALSE(save::messages_shown(s, 1));
    // The next turn starts every list anew.
    save::write_queued_messages(s, {});
    CHECK(read(s, 0).empty());
    CHECK_FALSE(save::messages_shown(s, 0));
}

TEST_CASE("turn messages: a full list gives up its lowest priority for a higher one only", "[save][messages]") {
    save::SaveFile s = save_with_lists(5, 3);
    const std::vector<std::pair<int, sim::Message>> sent{
        {1, numbered(1, 2)}, {1, numbered(2, 1)}, {1, numbered(3, 1)}, {1, numbered(4, 1)}, {1, numbered(5, 3)}};
    save::write_queued_messages(s, sent);
    // Record 4 is not more important than the lowest; record 5 replaces the last of the two lowest.
    CHECK(read(s, 1) == std::vector<sim::Message>{numbered(1, 2), numbered(2, 1), numbered(5, 3)});
}

TEST_CASE("turn messages: the living empires share the queue, an eliminated one gets no place (#410)",
          "[save][messages]") {
    save::SaveFile before = save_with_lists(8, 12);
    before.player_count = 7;
    for (save::Player& p : before.players) {
        p.raw[0x24] = 0;
    }
    before.players[1].raw[0x24] = 1;  // out of the game
    save::SaveFile s = before;
    save::share_message_queue(s, before);
    const std::vector<int> first{0, 0, 16, 33, 50, 66, 83}, capacity{16, 0, 17, 17, 16, 17, 17};
    for (std::size_t e = 0; e < first.size(); ++e) {
        CAPTURE(e);
        CHECK(int(s.tail[save::kMessageFirstOffset - save::kTailOffset + e]) == first[e]);
        CHECK(int(s.tail[save::kMessageCapacityOffset - save::kTailOffset + e]) == capacity[e]);
    }
    save::write_queued_messages(s, std::vector<std::pair<int, sim::Message>>{{1, numbered(1)}, {2, numbered(2)}});
    CHECK(read(s, 1).empty());
    CHECK(read(s, 2) == std::vector<sim::Message>{numbered(2)});
}

TEST_CASE("turn messages: numbers of a broken file stay inside the queue", "[save][messages]") {
    save::SaveFile s = save_with_lists(5, 20);
    s.tail[save::kMessageFirstOffset - save::kTailOffset] = 250;
    s.tail[save::kMessageCapacityOffset - save::kTailOffset] = 255;
    s.tail[save::kMessageCountOffset - save::kTailOffset] = 255;
    CHECK(read(s, 0).empty());
    s.tail[save::kMessageFirstOffset - save::kTailOffset] = 90;
    CHECK(read(s, 0).size() == 10);
}
