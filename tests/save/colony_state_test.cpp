// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colony and star system views of a save (synthetic saves, no game data).
#include "openmoo2/save/colony_state.hpp"

#include <catch2/catch_test_macros.hpp>

#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint16_t kColony = 3;
constexpr std::uint16_t kPlanet = 5;
constexpr std::uint8_t kStar = 2;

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

save::SaveFile parsed(const save::Bytes& bytes) {
    auto s = save::parse_save(bytes, "test");
    REQUIRE(s);
    return std::move(*s);
}

}  // namespace

TEST_CASE("colony view: the fields the colony screen shows", "[save][colony]") {
    const save::SaveFile s = parsed(colony_save());
    auto v = save::to_colony_view(s, kColony, 0, "test");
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
    // another viewer sees the officer slot of its own player
    auto other = save::to_colony_view(s, kColony, 1, "test");
    REQUIRE(other);
    CHECK(other->officer_assigned);
}

TEST_CASE("colony view: damaged records are errors with the offset and value", "[save][colony]") {
    const std::size_t c = save::kColonyOffset + kColony * save::kColonySize;
    {
        save::Bytes b = colony_save();
        b[c + save::kColonyPlanetTypeOffset] = 10;
        auto v = save::to_colony_view(parsed(b), kColony, 0, "test");
        REQUIRE_FALSE(v);
        CHECK(v.error().message.find("planet type value 10") != std::string::npos);
        CHECK(v.error().offset == c + save::kColonyPlanetTypeOffset);
    }
    {
        save::Bytes b = colony_save();
        b[c + save::kColonyPopulationOffset] = 43;
        auto v = save::to_colony_view(parsed(b), kColony, 0, "test");
        REQUIRE_FALSE(v);
        CHECK(v.error().message.find("population value 43") != std::string::npos);
    }
    {
        save::Bytes b = colony_save();
        b[save::kPlayerOffset + save::kPlayerRaceOffset] = 13;
        auto v = save::to_colony_view(parsed(b), kColony, 0, "test");
        REQUIRE_FALSE(v);
        CHECK(v.error().message.find("race value 13") != std::string::npos);
    }
    {
        save::Bytes b = colony_save();
        b[c] = save::kColonyFreeOwner;
        auto v = save::to_colony_view(parsed(b), kColony, 0, "test");
        REQUIRE_FALSE(v);
        CHECK(v.error().message.find("colony slot 3 is free") != std::string::npos);
    }
    CHECK_FALSE(save::to_colony_view(parsed(colony_save()), 999, 0, "test"));
}

TEST_CASE("star system view: the orbit slots with their colonies", "[save][colony]") {
    const save::SaveFile s = parsed(colony_save());
    auto v = save::to_star_system_view(s, kStar, 0, "test");
    REQUIRE(v);
    CHECK(v->star == kStar);
    CHECK_FALSE(v->slots[0].present);
    REQUIRE(v->slots[1].present);
    CHECK(v->slots[1].planet_type == 4);  // an own colony shows its effective type, not the planet record's
    CHECK_FALSE(v->slots[1].outpost);
    CHECK(v->name.size() <= 15);
    CHECK(v->slots[1].colony == kColony);
    CHECK(v->slots[1].own);
    auto foreign = save::to_star_system_view(s, kStar, 1, "test");
    REQUIRE(foreign);
    CHECK_FALSE(foreign->slots[1].own);
    CHECK_FALSE(save::to_star_system_view(s, 99, 0, "test"));
}

TEST_CASE("star system view: the wormhole's other end, and whether the viewer explored it", "[save][colony]") {
    save::Bytes b = colony_save();
    const std::size_t s2 = save::kStarOffset + kStar * save::kStarSize;
    const std::size_t s1 = save::kStarOffset + 1 * save::kStarSize;
    b[s2 + 0x29] = 0xFF;  // none
    {
        auto v = save::to_star_system_view(parsed(b), kStar, 0, "test");
        REQUIRE(v);
        CHECK_FALSE(v->wormhole);
    }
    b[s2 + 0x29] = 1;
    b[s1 + 0x33] = 0;
    {
        auto v = save::to_star_system_view(parsed(b), kStar, 0, "test");
        REQUIRE(v);
        CHECK(v->wormhole);
        CHECK_FALSE(v->wormhole_end_explored);
    }
    b[s1 + 0x33] = 0x01;  // viewer 0 explored star 1
    {
        auto v = save::to_star_system_view(parsed(b), kStar, 0, "test");
        REQUIRE(v);
        CHECK(v->wormhole_end_explored);
        CHECK(v->wormhole_end_name == parsed(b).stars[1].name);
        auto other = save::to_star_system_view(parsed(b), kStar, 1, "test");
        REQUIRE(other);
        CHECK_FALSE(other->wormhole_end_explored);
    }
}
