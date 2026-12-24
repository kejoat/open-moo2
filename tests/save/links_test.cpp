// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The links between the records of a save and the lengths of the lists in them (#689, #714, #991): each impossible one
// is found, rests in records not in use are not, and no real save has one (needs MOO2_SAVE_DIR).
#include "openmoo2/save/links.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <initializer_list>
#include <string>

#include "openmoo2/content/paths.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;
using enum RecordKind;

namespace {

template <class Raw>
void put16(Raw& raw, std::size_t at, std::uint16_t v) {
    raw[at] = static_cast<std::uint8_t>(v & 0xFF);
    raw[at + 1] = static_cast<std::uint8_t>(v >> 8);
}
void empty_build_list(Colony& c) {
    for (std::size_t k = 0; k < 7; ++k) {
        put16(c.raw, 0x115 + 2 * k, 0xFFFF);
    }
}

// Star 3 has planet 7, planet 7 colony 2 of empire 1; ship 4 stands at star 3.
SaveFile a_game() {
    auto save = parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(save.has_value());
    save->header.colony_slot_high_water = 5;
    save->stars[3].orbit[1] = 7;
    save->planets[7].star = 3;
    save->planets[7].colony = 2;
    save->colonies[2].owner = 1;
    save->colonies[2].planet = 7;
    save->colonies[2].population = 0;
    empty_build_list(save->colonies[2]);
    save->ships[4].mode = 0;
    save->ships[4].star_or_trip = 3;
    save->ships[4].owner = 1;
    put16(save->ships[4].raw, 0x74, 0xFFFF);
    return std::move(*save);
}

// Leader `l` in the service of empire 1, at `post`.
void hire(SaveFile& s, std::size_t l, bool colonial, int status, std::uint16_t post) {
    const std::size_t at = l * 0x3B;
    s.star_gap[at + 0x23] = colonial ? 1 : 0;
    put16(s.star_gap, at + 0x35, post);
    s.star_gap[at + 0x39] = static_cast<std::uint8_t>(status);
    s.star_gap[at + 0x3A] = 1;
}

}  // namespace

TEST_CASE("save links: a sound game and rests in unused records have no broken link", "[save][links]") {
    SaveFile s = a_game();
    CHECK_FALSE(broken_link(s).has_value());
    s.stars[s.star_count].orbit[0] = 5000;
    s.planets[s.planet_count].star = 250;
    s.colonies[1].planet = 5000;  // a free slot
    s.colonies[5].owner = 1;      // behind the slots in use
    s.colonies[5].planet = 5000;
    s.planets[8].colony = 3;                 // a colony that is gone
    s.ships[5].star_or_trip = 9999;          // a free slot
    s.ships[4].star_or_trip = s.star_count;  // the invaders' home
    CHECK_FALSE(broken_link(s).has_value());
    s.ships[4].mode = 2;
    s.ships[4].star_or_trip = static_cast<std::uint16_t>(1000 + s.star_count);
    CHECK_FALSE(broken_link(s).has_value());
    s.ships[4].mode = 7;  // lost in a battle: the number is a rest
    s.ships[4].star_or_trip = 548;
    CHECK_FALSE(broken_link(s).has_value());
}

TEST_CASE("save links: the last possible numbers are fine (#991)", "[save][links]") {
    SaveFile s = a_game();
    // A full colony of the last kind, a build list with the last building, the last ship slot and the codes between.
    s.colonies[2].population = 42;
    for (std::size_t k = 0; k < 42; ++k) {
        s.colonies[2].raw[0x0C + 4 * k] = 0x79;
    }
    const std::initializer_list<int> codes{48, 0, -1, -3, -38, -100, -599};
    std::size_t at = 0x115;
    for (const int code : codes) {
        put16(s.colonies[2].raw, at, static_cast<std::uint16_t>(code));
        at += 2;
    }
    s.stars[3].raw[0x29] = static_cast<std::uint8_t>(s.star_count - 1);
    s.stars[3].raw[0x42] = 66;
    put16(s.stars[3].raw, 0x54, static_cast<std::uint16_t>(s.star_count - 1));
    hire(s, 10, true, 0, static_cast<std::uint16_t>(s.star_count - 1));
    hire(s, 11, false, 1, 499);
    hire(s, 12, false, 4, 0xFFFF);
    auto& empire_1 = s.players[1].raw;
    put16(empire_1, 0x29, static_cast<std::uint16_t>(s.planet_count - 1));
    put16(empire_1, 0x40, 25);
    for (std::size_t k = 0; k < 25; ++k) {
        put16(empire_1, 0x42 + 4 * k, static_cast<std::uint16_t>((s.planet_count - 1) << 8));
    }
    empire_1[0x59E] = static_cast<std::uint8_t>(s.star_count - 1);
    empire_1[0x5A1] = 66;
    put16(s.ships[4].raw, 0x74, 66);
    for (const int owner :
         {0, 7, 8, 14}) {  // also an empire that is not in the game, the invaders and the last monster
        s.ships[4].owner = static_cast<std::uint8_t>(owner);
        const auto link = broken_link(s);
        INFO("owner " << owner);
        CHECK_FALSE(link.has_value());
    }
    // Rests of leaders nobody has, of stars for empires that are not in the game and of empires that are not.
    hire(s, 13, true, 0xFF, 5000);
    s.star_gap[13 * 0x3B + 0x3A] = 200;
    hire(s, 14, false, 5, 5000);
    s.stars[3].raw[0x42 + s.player_count] = 200;
    put16(s.players[s.player_count].raw, 0x40, 999);
    CHECK_FALSE(broken_link(s).has_value());
}

TEST_CASE("save links: every damaged link is found", "[save][links]") {
    SaveFile s = a_game();
    BrokenLink want;
    SECTION("star to planet") {
        s.stars[3].orbit[2] = s.planet_count;
        want = {.kind = star, .record = 3, .names = planet, .number = s.planet_count, .count = s.planet_count};
    }
    SECTION("planet to star") {
        s.planets[8].star = 250;
        want = {.kind = planet, .record = 8, .names = star, .number = 250, .count = s.star_count};
    }
    SECTION("planet to colony") {
        s.planets[7].colony = 250;
        want = {.kind = planet, .record = 7, .names = colony, .number = 250, .count = kColonySlots};
    }
    SECTION("colony to planet") {
        s.colonies[2].planet = 32000;
        want = {.kind = colony, .record = 2, .names = planet, .number = 32000, .count = s.planet_count};
    }
    SECTION("colony to empire") {
        s.colonies[2].owner = 200;
        want = {.kind = colony, .record = 2, .names = empire, .number = 200, .count = s.player_count};
    }
    SECTION("ship to star") {
        s.ships[4].mode = 1;
        s.ships[4].star_or_trip = 3;  // on its way the number is 500 + star
        want = {.kind = ship, .record = 4, .names = star, .number = -497, .count = s.star_count};
    }
    // The numbers of #991.
    SECTION("colonists of a colony") {
        const int people = GENERATE(43, 99, 254, 255);
        s.colonies[2].population = static_cast<std::uint8_t>(people);
        want = {.kind = colony, .record = 2, .names = colonist, .number = people, .count = 42, .holds = true};
    }
    SECTION("kind of a colonist") {
        s.colonies[2].population = 5;
        for (std::size_t k = 0; k < 5; ++k) {
            s.colonies[2].raw[0x0C + 4 * k] = k == 4 ? 0x7A : 0x71;
        }
        want = {.kind = colony, .record = 2, .names = people_kind, .number = 10, .count = 10};
    }
    SECTION("build list to building") {
        put16(s.colonies[2].raw, 0x115 + 2 * 6, 49);
        want = {.kind = colony, .record = 2, .names = building, .number = 49, .count = 49};
    }
    SECTION("build list to ship") {
        put16(s.colonies[2].raw, 0x115, static_cast<std::uint16_t>(-600));
        want = {.kind = colony, .record = 2, .names = ship, .number = 500, .count = kShipSlots};
    }
    SECTION("wormhole") {
        s.stars[3].raw[0x29] = static_cast<std::uint8_t>(s.star_count);
        want = {.kind = star, .record = 3, .names = star, .number = s.star_count, .count = s.star_count};
    }
    SECTION("governor of a star") {
        s.stars[3].raw[0x42 + 4] = 67;
        want = {.kind = star, .record = 3, .names = leader, .number = 67, .count = 67};
    }
    SECTION("where new ships gather") {
        put16(s.stars[3].raw, 0x54 + 2, 5000);
        want = {.kind = star, .record = 3, .names = star, .number = 5000, .count = s.star_count};
    }
    SECTION("empire of a leader") {
        hire(s, 10, true, 1, 0xFFFF);
        s.star_gap[10 * 0x3B + 0x3A] = 5;
        want = {.kind = leader, .record = 10, .names = empire, .number = 5, .count = s.player_count};
    }
    SECTION("star of a leader") {
        hire(s, 10, true, 1, s.star_count);
        want = {.kind = leader, .record = 10, .names = star, .number = s.star_count, .count = s.star_count};
    }
    SECTION("ship of a leader") {
        hire(s, 10, false, 1, 500);
        want = {.kind = leader, .record = 10, .names = ship, .number = 500, .count = kShipSlots};
    }
    SECTION("home planet") {
        put16(s.players[4].raw, 0x29, s.planet_count);
        want = {.kind = empire, .record = 4, .names = planet, .number = s.planet_count, .count = s.planet_count};
    }
    SECTION("star of a computer player") {
        s.players[1].raw[0x59E] = 254;
        want = {.kind = empire, .record = 1, .names = star, .number = 254, .count = s.star_count};
    }
    SECTION("leader offered to an empire") {
        s.players[1].raw[0x5A1] = 67;
        want = {.kind = empire, .record = 1, .names = leader, .number = 67, .count = 67};
    }
    SECTION("colonists on their way") {
        const int n = GENERATE(26, 1000, -1);
        put16(s.players[1].raw, 0x40, static_cast<std::uint16_t>(n));
        want = {.kind = empire, .record = 1, .names = traveller, .number = n, .count = 25, .holds = true};
    }
    SECTION("planet of a colonist on his way") {
        put16(s.players[1].raw, 0x40, 2);
        put16(s.players[1].raw, 0x42, 0);
        put16(s.players[1].raw, 0x46, 0xC800);
        want = {.kind = empire, .record = 1, .names = planet, .number = 200, .count = s.planet_count};
    }
    SECTION("owner of a ship") {
        s.ships[4].owner = 15;
        want = {.kind = ship, .record = 4, .names = empire, .number = 15, .count = s.player_count};
    }
    SECTION("officer of a ship") {
        put16(s.ships[4].raw, 0x74, 67);
        want = {.kind = ship, .record = 4, .names = leader, .number = 67, .count = 67};
    }
    const auto link = broken_link(s);
    REQUIRE(link.has_value());
    CHECK(*link == want);
}

TEST_CASE("save links: real saves have no broken link (needs MOO2_SAVE_DIR)", "[save][links][data]") {
    const std::string dir = content::environment_variable("MOO2_SAVE_DIR");
    if (dir.empty()) {
        SKIP("MOO2_SAVE_DIR is not set");
    }
    std::size_t seen = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(dir)) {
        if (!entry.is_regular_file() || entry.file_size() != kStandardSize) {
            continue;
        }
        const auto save = read_save_file(entry.path());
        if (!save || save->header.header_u32_0 != kFormatVersion) {
            continue;
        }
        ++seen;
        INFO(entry.path().filename().string());
        CHECK_FALSE(broken_link(*save).has_value());
    }
    CHECK(seen > 0);
}
