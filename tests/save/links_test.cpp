// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The links between the records of a save (#689, #714): each damaged one is found, rests in records not in use are
// not, and no real save has one (needs MOO2_SAVE_DIR).
#include "openmoo2/save/links.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>

#include "openmoo2/content/paths.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;
using enum RecordKind;

namespace {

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
    save->ships[4].mode = 0;
    save->ships[4].star_or_trip = 3;
    return std::move(*save);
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
