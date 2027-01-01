// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The marks the screens leave in a game (#259): the information screen's byte and the last colony of a star. Synthetic
// data only; the expected bytes are those the original wrote in the same steps (2026-12-19).
#include "openmoo2/save/player_marks.hpp"

#include <catch2/catch_test_macros.hpp>

#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kStar = 3;

// A synthetic game without colonies in the way.
save::SaveFile game() {
    auto parsed = save::parse_save(test::synthetic_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
    }
    for (save::Planet& p : parsed->planets) {
        p.colony = 0xFFFF;
    }
    for (save::Star& s : parsed->stars) {
        s.orbit.fill(0xFFFF);
        for (std::size_t e = 0; e < 8; ++e) {
            s.raw[save::kStarLastColonyOffset + e] = 0;
        }
    }
    return std::move(*parsed);
}

// Founds a colony or outpost on an orbit of the test star.
void found(save::SaveFile& s, std::uint16_t colony, std::uint8_t owner, std::uint8_t orbit, bool outpost = false) {
    const auto planet = static_cast<std::uint16_t>(10 + orbit);
    s.stars[kStar].orbit[orbit] = planet;
    s.planets[planet].colony = colony;
    s.planets[planet].star = kStar;
    s.planets[planet].orbit = orbit;
    s.colonies[colony].owner = owner;
    s.colonies[colony].planet = planet;
    s.colonies[colony].raw[save::kColonyOutpostOffset] = outpost ? 1 : 0;
}

// The star's last-colony mark of an empire.
std::uint8_t noted(const save::SaveFile& s, std::size_t empire = 0) {
    return s.stars[kStar].raw[save::kStarLastColonyOffset + empire];
}

}  // namespace

TEST_CASE("player marks: the information screen's graphs and page share a byte", "[save][marks]") {
    save::SaveFile s = game();
    std::uint8_t& byte = s.players[0].raw[save::kPlayerInfoScreenOffset];
    byte = 0x4F;
    save::set_info_graphs(s, 0, {false, true, true, true});
    CHECK(byte == 0x4E);
    save::set_info_page(s, 0, 0);
    CHECK(byte == 0x0E);
    save::set_info_page(s, 0, 2);
    CHECK(byte == 0x2E);
    byte = 0xFF;  // the top bit belongs to neither
    save::set_info_graphs(s, 0, {});
    save::set_info_page(s, 0, 1);
    CHECK(byte == 0x90);
    const auto other = s.players[1].raw;
    save::set_info_page(s, -1, 3);
    save::set_info_page(s, 8, 3);
    CHECK(s.players[1].raw == other);
}

TEST_CASE("player marks: the colony looked at last opens, else the first one that is no outpost", "[save][marks]") {
    save::SaveFile s = game();
    CHECK_FALSE(save::colony_to_open(s, kStar, 0));
    found(s, 4, 1, 1);        // another empire
    found(s, 5, 0, 2, true);  // an outpost
    found(s, 6, 0, 3);
    found(s, 7, 0, 4);
    CHECK(save::colony_to_open(s, kStar, 0) == 6);
    CHECK(noted(s) == 3);
    CHECK(noted(s, 1) == 0);
    save::note_colony_opened(s, 7, 0);
    CHECK(noted(s) == 4);
    CHECK(save::colony_to_open(s, kStar, 0) == 7);
    save::note_colony_opened(s, 5, 0);  // never for an outpost
    CHECK(noted(s) == 4);
    // A noted orbit with an outpost of the empire still counts, the original then tells so in a box.
    s.stars[kStar].raw[save::kStarLastColonyOffset] = 2;
    CHECK(save::colony_to_open(s, kStar, 0) == 5);
    // The colony is lost: the search starts again.
    save::note_colony_opened(s, 7, 0);
    s.colonies[7].owner = 1;
    CHECK(save::colony_to_open(s, kStar, 0) == 6);
    CHECK_FALSE(save::colony_to_open(s, 999, 0));
    CHECK_FALSE(save::colony_to_open(s, kStar, 8));
}

TEST_CASE("player marks: the notice of a colony is read once, also in the written save (#315)", "[save][marks]") {
    save::SaveFile s = game();
    s.colonies[6].queue = {-2, 11, 12, 13, 14, 15, 16, 21};
    CHECK(save::colony_notice(s, 6) == 21);
    save::clear_colony_notice(s, 6);
    CHECK(save::colony_notice(s, 6) == save::kNoColonyNotice);
    const auto bytes = save::serialize_save(s);
    REQUIRE(bytes.has_value());
    const auto parsed = save::parse_save(*bytes, "s.gam");
    REQUIRE(parsed.has_value());
    CHECK(parsed->colonies[6].queue == std::array<std::int16_t, 8>{-2, 11, 12, 13, 14, 15, 16, -1});
    CHECK(save::colony_notice(s, s.colonies.size()) == save::kNoColonyNotice);
    save::clear_colony_notice(s, s.colonies.size());  // nothing happens
}

TEST_CASE("player marks: a new game notes the first colonies of the player only", "[save][marks]") {
    save::SaveFile s = game();
    found(s, 6, 0, 3);
    found(s, 7, 1, 4);
    save::note_first_colonies(s, 0);
    CHECK(noted(s, 0) == 3);
    CHECK(noted(s, 1) == 0xFF);
    CHECK(s.stars[0].raw[save::kStarLastColonyOffset] == 0xFF);
}

TEST_CASE("player marks: a star without a noted colony opens the one a new game would have noted", "[save][marks]") {
    save::SaveFile s = game();
    found(s, 6, 0, 3);
    found(s, 7, 1, 4);
    save::note_first_colonies(s, 1);  // of several people only the last one keeps a mark
    CHECK(noted(s, 0) == 0xFF);
    save::SaveFile alone = s;
    save::note_first_colonies(alone, 0);
    CHECK(noted(alone, 0) == 3);
    CHECK(save::colony_to_open(s, kStar, 0) == save::colony_to_open(alone, kStar, 0));
    CHECK(save::colony_to_open(s, kStar, 1) == 7);
    CHECK(noted(s, 0) == 3);
}
