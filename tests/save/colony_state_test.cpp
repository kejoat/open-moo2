// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colony and star system views of a save (synthetic saves, no game data).
#include "openmoo2/save/colony_state.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint16_t kColony = 3;
constexpr std::uint16_t kPlanet = 5;
constexpr std::uint8_t kStar = 2;

// Writes little-endian values into the save image.
void put16(save::Bytes& b, std::size_t off, std::uint16_t v) {
    b[off] = static_cast<std::uint8_t>(v & 0xFF);
    b[off + 1] = static_cast<std::uint8_t>(v >> 8);
}
void put32(save::Bytes& b, std::size_t off, std::uint32_t v) {
    put16(b, off, static_cast<std::uint16_t>(v & 0xFFFF));
    put16(b, off + 2, static_cast<std::uint16_t>(v >> 16));
}

// Colony 3 of empire 0 on planet 5 (star 2, orbit 1): four pops, a satellite flag, production numbers.
save::Bytes colony_save() {
    save::Bytes b = test::synthetic_save_bytes(3);
    const std::size_t c = save::kColonyOffset + kColony * save::kColonySize;
    for (std::size_t i = 0; i < save::kColonySize; ++i) {
        b[c + i] = 0;
    }
    b[c] = 0;  // owner
    put16(b, c + 2, kPlanet);
    b[c + save::kColonyPopulationOffset] = 4;
    put32(b, c + save::kColonyPopOffset + 0, 0x200);          // empire 0, farmer, employed
    put32(b, c + save::kColonyPopOffset + 4, 0x280 | 1);      // empire 1 (race 5), worker, employed
    put32(b, c + save::kColonyPopOffset + 8, 0x300 | 0x400);  // scientist, employed, conquered
    put32(b, c + save::kColonyPopOffset + 12, 0x100);         // scientist-less: job 2 but no employed bit -> unemployed
    b[c + save::kColonyPlanetTypeOffset] = 4;
    put16(b, c + save::kColonyProductionOffset + 0, 8);   // food
    put16(b, c + save::kColonyProductionOffset + 6, 15);  // BC
    b[c + save::kColonySpentOffset + 0] = 8;
    b[c + save::kColonySpentOffset + 3] = 3;
    put16(b, c + save::kColonyNetOffset + 6, static_cast<std::uint16_t>(-12));
    put16(b, c + save::kColonyPollutionOffset, 7);
    b[c + save::kColonyReplicatedOffset] = 5;
    put16(b, c + save::kColonyIndustryTaxOffset, 300);
    b[c + save::kColonyBuildingFlagsOffset + 41] = 1;
    // planet 5: colony 3, star 2, orbit 1, type 7, scenery 2
    const std::size_t p = save::kPlanetOffset + kPlanet * save::kPlanetSize;
    put16(b, p, kColony);
    b[p + 2] = kStar;
    b[p + 3] = 1;
    b[p + 8] = 7;
    b[p + 9] = 2;
    // players 0 and 1: race 2 / 5, government 3
    const std::size_t p0 = save::kPlayerOffset;
    b[p0 + save::kPlayerRaceOffset] = 2;
    b[p0 + save::kPlayerGovernmentOffset] = 3;
    b[p0 + save::kPlayerSize + save::kPlayerRaceOffset] = 5;
    // star 2: orbit slots 0xFFFF except slot 1 = planet 5; no officer for viewer 0
    const std::size_t s = save::kStarOffset + kStar * save::kStarSize;
    for (std::size_t k = 0; k < 5; ++k) {
        put16(b, s + 0x4A + 2 * k, static_cast<std::uint16_t>(k == 1 ? kPlanet : 0xFFFF));
    }
    b[s + save::kStarOfficerOffset] = 0xFF;
    b[s + save::kStarOfficerOffset + 1] = 0x03;
    return b;
}

// Parses the image as a save.
save::SaveFile parsed(const save::Bytes& bytes) {
    auto s = save::parse_save(bytes, "test");
    REQUIRE(s);
    return std::move(*s);
}

}  // namespace

TEST_CASE("colony view: the fields the colony screen shows", "[save][colony]") {
    const save::SaveFile s = parsed(colony_save());
    auto v = save::to_colony_view(s, kColony, 0, {}, "test");
    REQUIRE(v);
    CHECK(v->colony == kColony);
    CHECK(v->owner == 0);
    CHECK(v->star == kStar);
    CHECK(v->orbit == 1);
    CHECK(v->planet_type == 4);  // the colony's copy, not the planet record's 7
    CHECK(v->scenery == 2);
    CHECK(v->population == 4);
    CHECK(v->owner_race == 2);
    CHECK(v->government == 3);
    CHECK_FALSE(v->officer_assigned);
    CHECK(v->buildings[41]);
    CHECK_FALSE(v->buildings[40]);
    REQUIRE(v->pops.size() == 4);
    CHECK(v->pops[0].job == 0);
    CHECK(v->pops[0].race == 2);
    CHECK(v->pops[0].employed);
    CHECK(v->pops[1].job == 1);
    CHECK(v->pops[1].race == 5);  // the race of empire 1
    CHECK(v->pops[2].conquered);
    CHECK(v->pops[2].job == 2);
    CHECK_FALSE(v->pops[3].employed);
    CHECK(v->production[0].total == 8);
    CHECK(v->production[0].spent == 8);
    CHECK(v->production[3].total == 15);
    CHECK(v->production[3].spent == 3);
    CHECK(v->production[3].net == -12);  // kept as stored: left over after the upkeep, negated
    CHECK(v->pollution == 7);
    CHECK(v->replicated == 5);
    CHECK(v->industry_taxed == 300);
    // another viewer sees the officer slot of its own player
    auto other = save::to_colony_view(s, kColony, 1, {}, "test");
    REQUIRE(other);
    CHECK(other->officer_assigned);
}

TEST_CASE("colony view: damaged records are errors with the offset and value", "[save][colony]") {
    const std::size_t c = save::kColonyOffset + kColony * save::kColonySize;
    {
        save::Bytes b = colony_save();
        b[c + save::kColonyPlanetTypeOffset] = 10;
        auto v = save::to_colony_view(parsed(b), kColony, 0, {}, "test");
        REQUIRE_FALSE(v);
        CHECK(v.error().message.find("planet type value 10") != std::string::npos);
        CHECK(v.error().offset == c + save::kColonyPlanetTypeOffset);
    }
    {
        save::Bytes b = colony_save();
        b[c + save::kColonyPopulationOffset] = 43;
        auto v = save::to_colony_view(parsed(b), kColony, 0, {}, "test");
        REQUIRE_FALSE(v);
        CHECK(v.error().message.find("population value 43") != std::string::npos);
    }
    {
        save::Bytes b = colony_save();
        b[save::kPlayerOffset + save::kPlayerRaceOffset] = 13;
        auto v = save::to_colony_view(parsed(b), kColony, 0, {}, "test");
        REQUIRE_FALSE(v);
        CHECK(v.error().message.find("race value 13") != std::string::npos);
    }
    {
        save::Bytes b = colony_save();
        b[c] = save::kColonyFreeOwner;
        auto v = save::to_colony_view(parsed(b), kColony, 0, {}, "test");
        REQUIRE_FALSE(v);
        CHECK(v.error().message.find("colony slot 3 is free") != std::string::npos);
    }
    CHECK_FALSE(save::to_colony_view(parsed(colony_save()), 999, 0, {}, "test"));
}

TEST_CASE("star system view: the orbit slots with their colonies", "[save][colony]") {
    save::SaveFile s = parsed(colony_save());
    save::set_full_stardate(s, 65536);  // the planets go on round their sun after turn 30,535 (#1639)
    auto v = save::to_star_system_view(s, kStar, 0, "test", sim::ViewOptions{});
    REQUIRE(v);
    CHECK(v->stardate_x10 == 65536);
    CHECK(v->star == kStar);
    CHECK_FALSE(v->slots[0].present);
    REQUIRE(v->slots[1].present);
    CHECK(v->slots[1].planet_type == 4);  // an own colony shows its effective type, not the planet record's
    CHECK_FALSE(v->slots[1].outpost);
    CHECK(v->name.size() <= 15);
    CHECK(v->slots[1].colony == kColony);
    CHECK(v->slots[1].own);
    auto foreign = save::to_star_system_view(s, kStar, 1, "test", sim::ViewOptions{});
    REQUIRE(foreign);
    CHECK_FALSE(foreign->slots[1].own);
    CHECK_FALSE(save::to_star_system_view(s, 99, 0, "test", sim::ViewOptions{}));
}

// The planets move by the whole date; the original's routine takes all 32 bits as well (#1604).
TEST_CASE("star system view: after turn 30,535 the date of the orbits does not begin again", "[save][colony][date]") {
    save::SaveFile s = parsed(colony_save());
    s.header.stardate_x10 = 1;
    s.header.raw[save::kStardateHighOffset] = 1;
    s.header.raw[save::kStardateHighOffset + 1] = 0;
    const auto v = save::to_star_system_view(s, kStar, 0, "test", sim::ViewOptions{});
    REQUIRE(v);
    CHECK(v->stardate_x10 == 65537);
}

TEST_CASE("star system view: the wormhole's other end, and whether the viewer explored it", "[save][colony]") {
    save::Bytes b = colony_save();
    const std::size_t s2 = save::kStarOffset + kStar * save::kStarSize;
    const std::size_t s1 = save::kStarOffset + 1 * save::kStarSize;
    b[s2 + 0x29] = 0xFF;  // none
    {
        auto v = save::to_star_system_view(parsed(b), kStar, 0, "test", sim::ViewOptions{});
        REQUIRE(v);
        CHECK_FALSE(v->wormhole);
    }
    b[s2 + 0x29] = 1;
    b[s1 + 0x33] = 0;
    {
        auto v = save::to_star_system_view(parsed(b), kStar, 0, "test", sim::ViewOptions{});
        REQUIRE(v);
        CHECK(v->wormhole);
        CHECK_FALSE(v->wormhole_end_explored);
    }
    b[s1 + 0x33] = 0x01;  // viewer 0 explored star 1
    {
        auto v = save::to_star_system_view(parsed(b), kStar, 0, "test", sim::ViewOptions{});
        REQUIRE(v);
        CHECK(v->wormhole_end_explored);
        CHECK(v->wormhole_end_name == parsed(b).stars[1].name);
        auto other = save::to_star_system_view(parsed(b), kStar, 1, "test", sim::ViewOptions{});
        REQUIRE(other);
        CHECK_FALSE(other->wormhole_end_explored);
    }
}

TEST_CASE("colony panel view: the readouts of the colony screen", "[save][colony]") {
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules);
    save::Bytes b = colony_save();
    const std::size_t c = save::kColonyOffset + kColony * save::kColonySize;
    const std::size_t star = save::kStarOffset + kStar * save::kStarSize;
    b[0x102] = 2;        // difficulty
    put16(b, 0x25B, 4);  // colony slots in use
    b[c + 0x0B] = 1;
    b[c + 7] = static_cast<std::uint8_t>(-3);
    put16(b, c + 0xB4, 500);
    put16(b, c + 0xB4 + 2, 75);
    put16(b, c + 0xC8, 61);
    b[c + 0xE0] = 0xFF;
    b[c + 0x12F] = 2;
    put16(b, c + 0x130, 4);
    put16(b, c + 0x132, 2);
    put16(b, c + 0x115, static_cast<std::uint16_t>(-3));
    b[star + 0x2A] = 1;  // empire 0 is blockaded here
    auto v = save::to_colony_panel_view(parsed(b), rules->economy, kColony, 0, "test", {});
    INFO((v ? std::string{} : v.error().message));
    REQUIRE(v);
    CHECK(v->star_name == parsed(b).stars[kStar].name);
    CHECK(v->planet_numeral == "I");  // the only occupied orbit
    CHECK(v->own_slot == 1);
    CHECK(v->focus == 1);
    CHECK(v->settled);
    CHECK(v->blockaded);
    CHECK_FALSE(v->plague);
    CHECK(v->growth_store == 575);
    CHECK(v->growth == 61);
    CHECK(v->employed == 3);
    CHECK(v->morale == -3);
    CHECK(v->grows_food);
    CHECK(v->marines == 4);
    CHECK(v->armour == 2);
    CHECK(v->officer == -1);
    CHECK(v->head.item == -3);
    CHECK(save::queue_item(parsed(b), kColony, 7).item == 7);
    CHECK(save::queue_item(parsed(b), kColony, 7).label.empty());
    REQUIRE(v->planets[1].present);
    CHECK_FALSE(v->planets[0].present);
    CHECK(v->planets[1].colony == kColony);
    CHECK(v->planets[1].planet_type == 4);
    CHECK(v->planets[1].own);
    CHECK(v->planets[1].population == 4);

    b[star + 0x2A] = 0;
    b[star + save::kStarOfficerOffset] = 2;  // leader record 2, three turns away
    const std::size_t leader = 0x19A9B + 2 * 59;
    b[leader] = 'Q';
    b[leader + 1] = 0;
    b[leader + 0x31] = 9;
    b[leader + 0x37] = 3;
    v = save::to_colony_panel_view(parsed(b), rules->economy, kColony, 0, "test", {});
    REQUIRE(v);
    CHECK_FALSE(v->blockaded);
    CHECK(v->officer == 2);
    CHECK(v->officer_name == "Q");
    CHECK(v->officer_portrait == 9);
    CHECK(v->officer_turns == 3);

    CHECK_FALSE(save::to_colony_panel_view(parsed(b), rules->economy, 4, 0, "test", {}));
    CHECK_FALSE(save::to_colony_panel_view(parsed(b), rules->economy, kColony, 200, "test", {}));
}

TEST_CASE("colony view: a colony rests at a blackout of its star or without people (#3031)", "[save][colony]") {
    constexpr std::size_t kBlackout = save::kEventOffset + 25 * 9, kState = 1, kTarget = 3;
    const auto rests = [](std::uint8_t state, std::uint16_t star, std::uint8_t people) {
        save::Bytes b = colony_save();
        REQUIRE(b.size() > kBlackout + 9);
        b[kBlackout + kState] = state;
        put16(b, kBlackout + kTarget, star);
        b[save::kColonyOffset + kColony * save::kColonySize + save::kColonyPopulationOffset] = people;
        const auto v = save::to_colony_view(parsed(b), kColony, 0, {}, "test");
        REQUIRE(v);
        return v->at_rest;
    };
    for (const int state : {2, 4, 6}) {
        CHECK(rests(static_cast<std::uint8_t>(state), kStar, 4));
        CHECK_FALSE(rests(static_cast<std::uint8_t>(state), kStar + 1, 4));
    }
    for (const int state : {0, 1, 3, 5}) {
        CHECK_FALSE(rests(static_cast<std::uint8_t>(state), kStar, 4));
    }
    CHECK(rests(0, kStar, 0));
}

TEST_CASE("colony view: the icon rows split by the whole net value as the options say (#2254)", "[save][colony]") {
    for (const bool on : {false, true}) {
        sim::ViewOptions options;
        options.whole_net = on;
        const auto v = save::to_colony_view(parsed(colony_save()), kColony, 0, options, "test");
        REQUIRE(v);
        CHECK(v->whole_net == on);
    }
}

TEST_CASE("colony panel view: an outpost on a built planet keeps its old picture without the switch (#2256)",
          "[save][colony]") {
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules);
    constexpr std::size_t kOutpostByte = 6, kClimate = 0xE2;
    const std::size_t c = save::kColonyOffset + kColony * save::kColonySize;
    for (const bool outpost : {false, true}) {
        for (const bool fixed : {false, true}) {
            CAPTURE(outpost, fixed);
            save::Bytes b = colony_save();
            put16(b, 0x25B, 4);  // colony slots in use
            b[0x102] = 2;        // difficulty
            b[c + kOutpostByte] = outpost ? 1 : 0;
            const auto before = parsed(b);
            const std::uint8_t own = before.planets[before.colonies[kColony].planet].type;
            const std::uint8_t kept = own == 5 ? 6 : 5;  // the record's byte, not the planet's
            b[c + kClimate] = kept;
            sim::ViewOptions options;
            options.owners_at_brown_stars = fixed;
            const auto v = save::to_colony_panel_view(parsed(b), rules->economy, kColony, 0, "test", options);
            REQUIRE(v);
            REQUIRE(v->planets[1].present);
            CHECK(v->planets[1].planet_type == (outpost && fixed ? own : kept));
        }
    }
}

TEST_CASE("colony panel view: a ship in work has the banner colour of its builder (#931)", "[save][colony]") {
    save::Bytes b = colony_save();
    constexpr std::size_t kShip = 4, kColour = 0x26, kPicture = 0x5C, kBuilder = 0x5D;
    const std::size_t ship = save::kShipOffset + kShip * save::kShipSize;
    b[ship + kPicture] = 45;
    b[save::kPlayerOffset + 1 * save::kPlayerSize + kColour] = 7;
    b[save::kPlayerOffset + 3 * save::kPlayerSize + kColour] = 0;
    const auto colour = [&](std::uint8_t builder) {
        b[ship + kBuilder] = builder;
        const auto item = save::queue_item(parsed(b), kColony, static_cast<std::int16_t>(-100 - 4));  // ship record 4
        CHECK(item.ship_picture == 45);
        return static_cast<int>(item.ship_colour);
    };
    CHECK(colour(1) == 7);
    CHECK(colour(3) == 0);
    CHECK(colour(8) == 8);  // no empire: the block of the monsters
}

TEST_CASE("star system view: a visited black hole shows its description or its guard (#250)", "[save][colony]") {
    save::Bytes b = colony_save();
    const std::size_t star = save::kStarOffset + kStar * save::kStarSize;
    constexpr std::size_t kStarColour = 0x16;
    const auto view = [&] {
        auto v = save::to_star_system_view(parsed(b), kStar, 0, "test", sim::ViewOptions{});
        REQUIRE(v);
        return *v;
    };
    b[star + save::kStarExploredOffset] = 0x01;
    b[star + 0x28] = 9;  // a guard
    CHECK(view().explored);
    CHECK_FALSE(view().monster_guard);  // an ordinary star shows its planets
    b[star + kStarColour] = 6;          // a black hole
    CHECK_FALSE(view().explored);
    CHECK(view().monster_guard);
    b[star + 0x28] = 0;
    CHECK_FALSE(view().monster_guard);
    b[star + 0x28] = 9;
    b[star + save::kStarExploredOffset] = 0;
    CHECK_FALSE(view().monster_guard);
}

TEST_CASE("star system view: an all-seeing viewer may view an unexplored star (not a black hole)", "[save][colony]") {
    save::Bytes b = colony_save();
    const std::size_t star = save::kStarOffset + kStar * save::kStarSize;
    const std::size_t player = save::kPlayerOffset;
    b[star + save::kStarExploredOffset] = 0;
    b[player + save::kPlayerAllSeeingOffset] = 0;
    b[player + 0xE75] = 0;
    {
        auto v = save::to_star_system_view(parsed(b), kStar, 0, "test", sim::ViewOptions{});
        REQUIRE(v);
        CHECK_FALSE(v->explored);
    }
    b[player + save::kPlayerAllSeeingOffset] = 1;
    {
        auto v = save::to_star_system_view(parsed(b), kStar, 0, "test", sim::ViewOptions{});
        REQUIRE(v);
        CHECK(v->explored);
    }
    b[player + save::kPlayerAllSeeingOffset] = 0;
    b[player + 0xE75] = 1;  // a hired officer with the lore skill
    {
        auto v = save::to_star_system_view(parsed(b), kStar, 0, "test", sim::ViewOptions{});
        REQUIRE(v);
        CHECK(v->explored);
    }
}

TEST_CASE("star system view: a wormhole to a star above 127 shows in a larger galaxy", "[save][colony][large]") {
    save::SaveFile s = parsed(colony_save());
    s.stars[kStar].raw[0x29] = 200;
    auto damaged = save::to_star_system_view(s, kStar, 0, "test", sim::ViewOptions{});
    REQUIRE(damaged);
    CHECK_FALSE(damaged->wormhole);  // no star of this galaxy
    s.stars.resize(214);
    s.star_count = 213;
    s.stars[200].name = "Far";
    auto v = save::to_star_system_view(s, kStar, 0, "test", sim::ViewOptions{});
    REQUIRE(v);
    CHECK(v->wormhole);
    CHECK(v->wormhole_end_name == "Far");
    s.stars[kStar].raw[0x29] = 0xFF;
    auto none = save::to_star_system_view(s, kStar, 0, "test", sim::ViewOptions{});
    REQUIRE(none);
    CHECK_FALSE(none->wormhole);
}
