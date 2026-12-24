// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The hall of fame (issue #207, docs/re/hall-of-fame.md): file layout, load order, insertion rule and message choice.
#include "openmoo2/sim/hall_of_fame.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

using namespace openmoo2::sim;

namespace {

// A full table with made-up names and falling scores.
HallOfFame table() {
    HallOfFame h;
    for (std::size_t i = 0; i < kHallEntries; ++i) {
        h.entries[i] = {"L" + std::to_string(i), static_cast<std::int16_t>(100 + 10 * i), static_cast<std::int16_t>(i),
                        static_cast<std::uint8_t>(i % 5), "R" + std::to_string(i)};
    }
    return h;
}

}  // namespace

TEST_CASE("hall of fame: the file layout round-trips and is 452 bytes", "[sim][hall]") {
    const HallOfFame h = table();
    const auto bytes = h.serialize();
    REQUIRE(bytes.size() == kHallFileBytes);
    CHECK(bytes[0] == 0x82);
    CHECK(bytes[1] == 0x00);
    CHECK(bytes[2] == 'L');
    CHECK(bytes[2 + 20 + 1] == '1');
    // scores start at 202, race words at 222, difficulty bytes at 242, race names at 252
    CHECK(bytes[202] == 100);
    CHECK(bytes[202 + 2] == 110);
    CHECK(bytes[222 + 2 * 3] == 3);
    CHECK(bytes[242 + 4] == 4);
    CHECK(bytes[252] == 'R');
    const auto back = HallOfFame::parse(bytes);
    REQUIRE(back);
    CHECK(back->entries == h.entries);
}

TEST_CASE("hall of fame: a wrong size or marker is an error naming the values", "[sim][hall]") {
    auto bytes = table().serialize();
    auto short_file = bytes;
    short_file.pop_back();
    const auto a = HallOfFame::parse(short_file);
    REQUIRE_FALSE(a);
    CHECK(a.error().find("451") != std::string::npos);
    bytes[0] = 0x81;
    const auto b = HallOfFame::parse(bytes);
    REQUIRE_FALSE(b);
    CHECK(b.error().find("129") != std::string::npos);
}

TEST_CASE("hall of fame: loading puts the entries in ascending score order", "[sim][hall]") {
    HallOfFame h = table();
    std::swap(h.entries[0], h.entries[7]);
    const auto back = HallOfFame::parse(h.serialize());
    REQUIRE(back);
    for (std::size_t i = 1; i < kHallEntries; ++i) {
        CHECK(back->entries[i - 1].score <= back->entries[i].score);
    }
}

TEST_CASE("hall of fame: a score is entered above the entries it beats, the lowest drops out", "[sim][hall]") {
    HallOfFame h = table();  // 100 .. 190
    const HallEntry e{"New", 155, 3, 2, "Race"};
    const auto out = h.insert(e);
    REQUIRE(out.inserted);
    CHECK(out.place == 5);  // 150 is the last entry at most 155
    CHECK(out.message == HallMessage::good);
    CHECK(h.entries[5] == e);
    CHECK(h.entries[0].score == 110);  // 100 dropped out
    CHECK(h.entries[4].score == 150);  // the entries below the place moved down one place
    CHECK(h.entries[6].score == 160);
    for (std::size_t i = 1; i < kHallEntries; ++i) {
        CHECK(h.entries[i - 1].score <= h.entries[i].score);
    }
}

TEST_CASE("hall of fame: a best score gets the other message, a tie replaces the equal entry", "[sim][hall]") {
    HallOfFame h = table();
    const auto top = h.insert({"Top", 500, 0, 0, "R"});
    CHECK(top.inserted);
    CHECK(top.place == kHallEntries - 1);
    CHECK(top.message == HallMessage::best);
    HallOfFame t = table();
    const auto tie = t.insert({"Tie", 190, 0, 0, "R"});  // equal to the best: the "best" text, the entry is replaced
    CHECK(tie.inserted);
    CHECK(tie.place == kHallEntries - 1);
    CHECK(tie.message == HallMessage::best);
    CHECK(t.entries[kHallEntries - 1].leader == "Tie");
    CHECK(t.entries[kHallEntries - 2].score == 190);  // the old best moved down
}

TEST_CASE("hall of fame: a score below every entry changes nothing; a cheat flag enters nothing", "[sim][hall]") {
    HallOfFame h = table();
    const auto low = h.insert({"Low", 50, 0, 0, "R"});
    CHECK_FALSE(low.inserted);
    CHECK(low.message == HallMessage::none);
    CHECK(h.entries == table().entries);
    const auto cheat = h.insert({"Cheat", 500, 0, 0, "R"}, true);
    CHECK_FALSE(cheat.inserted);
    CHECK(cheat.message == HallMessage::cheated);  // it would have had a place: the message says why it has none
    CHECK(h.entries == table().entries);
    CHECK(h.insert({"Cheat", 50, 0, 0, "R"}, true).message == HallMessage::none);
}

// Recorded in the original 1.31 (2026-12-24): its generator before and after it filled the table of a missing file, and
// the scores it wrote.
TEST_CASE("hall of fame: the default table draws and scores as the original's, its best entry drops first (#235)",
          "[sim][hall]") {
    std::vector<std::string> races;
    std::vector<std::string> leaders;
    for (int r = 0; r < 13; ++r) {
        races.push_back("R" + std::to_string(r));
        for (std::size_t k = 0; k < HallOfFame::kLeadersPerRace; ++k) {
            leaders.push_back("L" + std::to_string(r) + "-" + std::to_string(k));
        }
    }
    Rng rng{0xfe34a1ef};
    HallOfFame h = HallOfFame::defaults(rng, races, leaders);
    CHECK(rng.seed() == 0x06da46b7);
    const std::array<std::int16_t, kHallEntries> scores{1600, 1470, 1335, 1250, 1125, 945, 805, 650, 530, 385};
    for (std::size_t i = 0; i < kHallEntries; ++i) {
        CHECK(h.entries[i].score == scores[i]);
        CHECK(h.entries[i].difficulty == i % 5);
        CHECK(h.entries[i].race == 0);
        CHECK_FALSE(h.entries[i].leader.empty());
    }
    CHECK(h.entries[0].race_name == "R5");
    CHECK(h.entries[1].race_name == "R5");
    const auto out = h.insert({"New", 748, 3, 0, "R3"});
    CHECK(out.inserted);
    CHECK(out.message == HallMessage::good);
    CHECK(out.place == 3);  // above 385, 530 and 650
    CHECK(h.entries[3].leader == "New");
    CHECK(h.entries[0].score == 385);
    CHECK(h.best_score() == 1470);  // the best default score is gone, not the lowest
    // Without names of the player's data the draws are the same.
    Rng bare{0xfe34a1ef};
    CHECK(HallOfFame::defaults(bare, {}, {}).entries[9].score == 385);
    CHECK(bare.seed() == 0x06da46b7);
}
