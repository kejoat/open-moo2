// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The links between the records of a save and the lengths of the lists in them (#689, #714, #991): each impossible one
// is found, rests in records not in use are not, and no real save has one (needs MOO2_SAVE_DIR).
#include "openmoo2/save/links.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <initializer_list>
#include <string>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/empire_fields.hpp"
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
    save->colonies[2].queue.fill(-1);  // the named fields win when a record is written, as for a wide game
    save->colonies[2].pop_job.fill(0x211);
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
    empire_1[0x89F] = 7;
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
    s.players[s.player_count].raw[0x89F] = 99;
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
    SECTION("government of an empire") {  // #2880
        const int form = GENERATE(8, 9, 127, 128, 255);
        s.players[1].raw[0x89F] = static_cast<std::uint8_t>(form);
        want = {.kind = empire, .record = 1, .names = government, .number = form, .count = 8};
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

namespace {

// Colony 2 with `people` colonists, the words of the first 60 those of a farmer.
void crowd(SaveFile& s, int people) {
    Colony& c = s.colonies[2];
    c.population = static_cast<std::uint8_t>(people);
    c.raw[0x0A] = static_cast<std::uint8_t>(people);
    for (int k = 0; k < std::min(people, 60); ++k) {
        put16(c.raw, 0x0C + 4 * static_cast<std::size_t>(k), 0x0211);
        put16(c.raw, 0x0E + 4 * static_cast<std::size_t>(k), 0);
    }
}
// The same growth for every kind in colony 2, the named fields too: they win when a record is written.
void set_growth(SaveFile& s, std::uint16_t growth) {
    Colony& c = s.colonies[2];
    for (std::size_t k = 0; k < 10; ++k) {
        put16(c.raw, 0xB4 + 2 * k, growth);
    }
    c.growth_acc_race.fill(growth);
}

}  // namespace

TEST_CASE("save links: colonists without a place are taken away and what they covered is put right (#1183)",
          "[save][links]") {
    SaveFile s = a_game();
    set_growth(s, 256);
    if (GENERATE(false, true)) {
        auto wide = widen_save(s, "wide");
        REQUIRE(wide.has_value());
        s = std::move(*wide);
    }
    const int people = GENERATE(43, 44, 51, 60, 61, 99, 255);
    CAPTURE(people, is_wide(s));
    // From 0xFC on nothing is worked out anew, and only a file nobody played has so many: that stays.
    const std::size_t end = std::min<std::size_t>(0xB4 + 4 * static_cast<std::size_t>(people - 42), 0xFC);
    crowd(s, people);
    const auto before = s.colonies[2].raw;
    const auto gone = take_surplus_away(s);
    REQUIRE(gone.size() == 1);
    CHECK(gone[0] == CrowdedColony{.colony = 2, .owner = 1, .people = static_cast<std::uint8_t>(people)});
    const Colony& c = s.colonies[2];
    CHECK(c.population == 42);
    CHECK(c.raw[0x0A] == 42);
    for (std::size_t at = 0; at < c.raw.size(); ++at) {
        const int want = at == 0x0A               ? 42
                         : at < 0xB4 || at >= end ? before[at]
                         : at == 0xDC             ? 0xFF  // the age, which stops there
                                                  : 0;
        INFO("byte " << at);
        CHECK(static_cast<int>(c.raw[at]) == want);
    }
    CHECK(c.growth_acc_race[0] == 0);
    CHECK_FALSE(broken_link(s).has_value());
    CHECK(take_surplus_away(s).empty());
}

TEST_CASE("save links: only colonies above 42 people are touched, and impossible growth starts again (#1183)",
          "[save][links]") {
    SaveFile s = a_game();
    set_growth(s, 300);
    SECTION("exactly full") {
        crowd(s, 42);
        const auto before = s.colonies[2].raw;
        CHECK(take_surplus_away(s).empty());
        CHECK(s.colonies[2].raw == before);
        CHECK_FALSE(broken_link(s).has_value());
    }
    SECTION("growth no colony has") {
        crowd(s, 43);
        put16(s.colonies[2].raw, 0xB4 + 2 * 5, GENERATE(std::uint16_t{1000}, std::uint16_t{0xFFFF}));
        CHECK(take_surplus_away(s).size() == 1);
        CHECK(s.colonies[2].growth_acc_race == std::array<std::uint16_t, 8>{0, 0, 300, 300, 300, 0, 300, 300});
        CHECK_FALSE(broken_link(s).has_value());
    }
    SECTION("a free slot and slots behind those in use") {
        crowd(s, 43);
        s.colonies[2].owner = kColonyFreeOwner;
        s.colonies[6] = s.colonies[2];
        s.colonies[6].owner = 1;
        CHECK(take_surplus_away(s).empty());
        CHECK(s.colonies[6].population == 43);
    }
}

TEST_CASE("save links: a colony with the mark of an offer as its owner goes to the empire it was offered to (#1184)",
          "[save][links]") {
    SaveFile s = a_game();
    const bool wide = GENERATE(false, true);
    if (wide) {
        auto w = widen_save(s, "wide");
        REQUIRE(w.has_value());
        s = std::move(*w);
    }
    CAPTURE(wide);
    const int offered = wide ? 16 : 8;
    const auto give = [&](int owner) {
        s.colonies[2].owner = static_cast<std::uint8_t>(owner);
        s.colonies[2].raw[0] = s.colonies[2].owner;
    };
    s.players[3].raw[0x24] = 0;
    SECTION("to an empire of the game") {
        give(offered + 3);
        REQUIRE(broken_link(s).has_value());
        CHECK(take_up_offers(s) == std::vector<std::uint8_t>{3});
        CHECK(s.colonies[2].owner == 3);
        CHECK(s.colonies[2].raw[0] == 3);
        CHECK(sim::empire_mask_has(s.stars[3].raw, 0x33, 3));
        CHECK(sim::empire_mask_has(s.stars[3].raw, 0x38, 3));
        CHECK_FALSE(broken_link(s).has_value());
        CHECK(take_up_offers(s).empty());
    }
    SECTION("to one that is out of the game: the computer empire with the most colonies takes it") {
        s.players[3].raw[0x24] = 1;
        for (const std::size_t e : {0U, 1U, 2U}) {
            s.players[e].raw[0x24] = 0;
            s.players[e].raw[0x28] = e == 0 ? 100 : 0;  // empire 0 is a human
        }
        s.colonies[3].owner = s.colonies[4].owner = 0;
        s.colonies[3].planet = s.colonies[4].planet = s.colonies[1].planet = 9;
        s.colonies[1].owner = 2;
        for (const std::size_t c : {1U, 3U, 4U}) {
            s.colonies[c].population = 0;
            empty_build_list(s.colonies[c]);
        }
        s.colonies[2].population = 2;
        put16(s.colonies[2].raw, 0x0C, 0x0235);  // of kind 5, at home in empire 3
        put16(s.colonies[2].raw, 0x0E, 0);
        put16(s.colonies[2].raw, 0x10, 0x0211);  // at home in empire 1
        put16(s.colonies[2].raw, 0x12, 0);
        give(offered + 3);
        CHECK(take_up_offers(s) == std::vector<std::uint8_t>{2});
        CHECK(s.colonies[2].owner == 2);
        CHECK(static_cast<int>(s.colonies[2].raw[0x0C]) == 0x25);
        CHECK(s.colonies[2].pop_job[0] == 0x225);
        CHECK(static_cast<int>(s.colonies[2].raw[0x10]) == 0x11);
        CHECK_FALSE(broken_link(s).has_value());
    }
    SECTION("to nobody, and to a number that is none") {
        for (std::size_t e = 0; e < s.players.size(); ++e) {
            s.players[e].raw[0x24] = 1;
        }
        for (const int owner : {offered + 3, offered + s.player_count, 200, 7}) {
            give(owner);
            INFO("owner " << owner);
            CHECK(take_up_offers(s).empty());
            CHECK(s.colonies[2].owner == owner);
            CHECK(broken_link(s).has_value());
        }
    }
}

TEST_CASE("save links: a colonist of a kind that does not exist becomes one of the colony's owner (#1183)",
          "[save][links]") {
    SaveFile s = a_game();
    s.colonies[2].population = 20;
    for (std::size_t k = 0; k < 20; ++k) {
        put16(s.colonies[2].raw, 0x0C + 4 * k, 0x0279);  // natives, the last kind
        put16(s.colonies[2].raw, 0x0E + 4 * k, 0);
    }
    CHECK(mend_kinds(s).empty());
    put16(s.colonies[2].raw, 0x0C + 4 * 3, 0x03DE);  // the rest of a growth number: kind 14, no job
    put16(s.colonies[2].raw, 0x0C + 4 * 19, 0x010B);
    put16(s.colonies[2].raw, 0x0E + 4 * 19, 700);
    REQUIRE(broken_link(s).has_value());
    CHECK(mend_kinds(s) == std::vector<std::uint8_t>{1});
    CHECK(s.colonies[2].pop_job[3] == 0x291);  // a worker of empire 1
    CHECK(static_cast<int>(s.colonies[2].raw[0x0C + 4 * 3]) == 0x91);
    CHECK(static_cast<int>(s.colonies[2].raw[0x0C + 4 * 19]) == 0x11);
    CHECK(static_cast<int>(s.colonies[2].raw[0x0D + 4 * 19]) == 3);  // a scientist stays one
    CHECK(static_cast<int>(s.colonies[2].raw[0x0E + 4 * 19]) == 0);
    CHECK(static_cast<int>(s.colonies[2].raw[0x0C]) == 0x79);
    CHECK_FALSE(broken_link(s).has_value());
}

TEST_CASE("save links: what may name nobody is put right (#1386)", "[save][links]") {
    const auto status = [](const SaveFile& s, std::size_t l) { return static_cast<int>(s.star_gap[l * 0x3B + 0x39]); };
    const auto employer = [](const SaveFile& s, std::size_t l) {
        return static_cast<int>(s.star_gap[l * 0x3B + 0x3A]);
    };
    const auto post = [](const SaveFile& s, std::size_t l) {
        return s.star_gap[l * 0x3B + 0x35] | (s.star_gap[l * 0x3B + 0x36] << 8);
    };
    const auto officer = [](const SaveFile& s) { return s.ships[4].raw[0x74] | (s.ships[4].raw[0x75] << 8); };
    SaveFile s = a_game();
    CHECK(mend_links(s, false) == 0);
    SECTION("a leader in service without an employer") {
        hire(s, 7, false, 0, 0xFFFF);
        s.star_gap[7 * 0x3B + 0x3A] = 0xFF;
        put16(s.ships[4].raw, 0x74, 7);
        CHECK_FALSE(broken_link(s).has_value());  // the original makes and plays such a game
        SaveFile classic = s;
        CHECK(mend_links(classic, true) == 0);
        CHECK(classic.star_gap == s.star_gap);
        CHECK(mend_links(s, false) == 1);
        CHECK(status(s, 7) == 0xFF);
        CHECK(employer(s, 7) == 0xFF);
        CHECK(officer(s) == 0xFFFF);
    }
    SECTION("an employer who is no empire, in both modes") {
        for (const bool as_original : {false, true}) {
            for (const int state : {0, 1, 4}) {
                CAPTURE(as_original, state);
                hire(s, 9, true, state, 3);
                s.star_gap[9 * 0x3B + 0x3A] = 200;
                s.star_gap[9 * 0x3B + 0x37] = 2;
                s.stars[3].raw[0x42 + 1] = 9;
                REQUIRE(broken_link(s).has_value());
                CHECK(mend_links(s, as_original) == 1);
                CHECK(status(s, 9) == 0xFF);
                CHECK(employer(s, 9) == 0xFF);
                CHECK(post(s, 9) == 0xFFFF);
                CHECK(static_cast<int>(s.star_gap[9 * 0x3B + 0x37]) == 0);
                CHECK(static_cast<int>(s.stars[3].raw[0x42 + 1]) == 0xFF);
            }
        }
    }
    SECTION("a post that does not exist") {
        hire(s, 10, false, 1, 500);
        hire(s, 11, true, 4, 200);
        REQUIRE(broken_link(s).has_value());
        CHECK(mend_links(s, true) == 2);
        CHECK(status(s, 10) == 0);  // he waits for a new one
        CHECK(employer(s, 10) == 1);
        CHECK(post(s, 10) == 0xFFFF);
        CHECK(status(s, 11) == 4);
    }
    SECTION("officer, governor, offer and gathering star") {
        put16(s.ships[4].raw, 0x74, 67);
        s.stars[3].raw[0x42] = 90;
        s.players[1].raw[0x5A1] = 67;
        s.players[1].raw[0x59E] = 200;
        REQUIRE(broken_link(s).has_value());
        CHECK(mend_links(s, true) == 4);
        CHECK(officer(s) == 0xFFFF);
        CHECK(static_cast<int>(s.stars[3].raw[0x42]) == 0xFF);
        CHECK(static_cast<int>(s.players[1].raw[0x5A1]) == 0xFF);
        CHECK(static_cast<int>(s.players[1].raw[0x59E]) == 0xFF);
    }
    CHECK_FALSE(broken_link(s).has_value());
    CHECK(mend_links(s, false) == 0);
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
        SaveFile copy = *save;
        CHECK(take_surplus_away(copy).empty());
        CHECK(take_up_offers(copy).empty());
        CHECK(mend_kinds(copy).empty());
        CHECK(mend_links(copy, true) == 0);
    }
    CHECK(seen > 0);
}

TEST_CASE("save links: invader ships of a size class without a design are taken away (#2045)", "[save][links]") {
    for (const bool as_original : {false, true}) {
        CAPTURE(as_original);
        SaveFile s = a_game();
        const auto place = [](std::size_t table, std::size_t size) { return table + 2 * size - kTailOffset; };
        s.tail.resize(std::max(s.tail.size(), place(kInvaderDeployedOffset, 9)), 0);
        s.tail[place(kInvaderBuiltOffset, 4)] = 3;  // the largest class with a design
        CHECK(mend_links(s, as_original) == 0);
        s.tail[place(kInvaderBuiltOffset, 5)] = 4;
        s.tail[place(kInvaderDefenseOffset, 8) + 1] = 1;
        s.tail[place(kInvaderDeployedOffset, 7)] = 0xFF;  // -1: fewer sent out than none
        s.tail[place(kInvaderDeployedOffset, 7) + 1] = 0xFF;
        CHECK(mend_links(s, as_original) == 3);
        CHECK(static_cast<int>(s.tail[place(kInvaderBuiltOffset, 4)]) == 3);
        s.tail[place(kInvaderDefenseOffset, 2)] = 0x20;  // 20000: a battle at their home would not end
        s.tail[place(kInvaderDefenseOffset, 2) + 1] = 0x4E;
        CHECK(mend_links(s, as_original) == 1);
        CHECK(static_cast<int>(s.tail[place(kInvaderDefenseOffset, 2)]) == 999 % 256);
        CHECK(static_cast<int>(s.tail[place(kInvaderDefenseOffset, 2) + 1]) == 999 / 256);
        CHECK(mend_links(s, as_original) == 0);
        for (std::size_t size = 5; size < 9; ++size) {
            for (const std::size_t table : {kInvaderDefenseOffset, kInvaderBuiltOffset, kInvaderDeployedOffset}) {
                CHECK(static_cast<int>(s.tail[place(table, size)]) == 0);
                CHECK(static_cast<int>(s.tail[place(table, size) + 1]) == 0);
            }
        }
    }
}

TEST_CASE("save links: fewer invader ships than none become none (#2967)", "[save][links]") {
    for (const bool as_original : {false, true}) {
        CAPTURE(as_original);
        for (const std::size_t table : {kInvaderDefenseOffset, kInvaderBuiltOffset, kInvaderDeployedOffset}) {
            for (std::size_t size = 0; size < 5; ++size) {
                CAPTURE(table, size);
                SaveFile s = a_game();
                const std::size_t at = table + 2 * size - kTailOffset;
                s.tail.resize(std::max(s.tail.size(), at + 2), 0);
                for (const std::uint16_t number : {std::uint16_t{0xFFFF}, std::uint16_t{0x8000}}) {
                    put16(s.tail, at, number);
                    CHECK(mend_links(s, as_original) == 1);
                    CHECK(static_cast<int>(s.tail[at]) == 0);
                    CHECK(static_cast<int>(s.tail[at + 1]) == 0);
                }
                put16(s.tail, at, 999);  // the most there may be stays
                CHECK(mend_links(s, as_original) == 0);
            }
        }
    }
}
