// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The things of the game a mod may name (#2490): how they are written, and that no two of them stand at one place.
#include "openmoo2/formats/own_name.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <set>
#include <utility>

using namespace openmoo2;

TEST_CASE("own names: a thing is a kind and a plain number", "[formats][mods][names]") {
    const auto building = formats::named_thing("building:7");
    REQUIRE(building);
    CHECK(building->kind->name == "building");
    CHECK(building->place() == 295 + 7);
    CHECK(building->written() == "building:7");
    CHECK(formats::named_thing("technology:0")->place() == 83);
    CHECK(formats::named_thing("race:12")->kind->race);
    for (const char* bad : {"", ":", "building", "building:", ":7", "Building:7", "buildings:7", "building:x",
                            "building:7x", "building: 7", "building:07", "building:-1", "building:+7", "building:0",
                            "building:49", "building:99999999999999999999", "building:7:7", "leader:1"}) {
        INFO(bad);
        CHECK_FALSE(formats::named_thing(bad));
    }
    // What is wrong can be said: an unknown kind, or a number of a known one.
    CHECK(formats::read_named_thing("leader:1").thing.kind == nullptr);
    CHECK(formats::read_named_thing("building:49").thing.kind == building->kind);
}

TEST_CASE("own names: every thing has a place of its own in the names of the data", "[formats][mods][names]") {
    constexpr std::size_t kNamesInData = 601;  // of each language
    std::set<std::pair<bool, std::size_t>> places;
    for (const formats::NameKind& kind : formats::name_kinds()) {
        INFO(kind.name);
        CHECK(kind.longest > 0);
        for (int n = kind.lowest; n <= kind.highest; ++n) {
            const formats::NamedThing thing{&kind, n};
            CHECK(places.emplace(kind.race, thing.place()).second);
            CHECK((kind.race || thing.place() < kNamesInData));
            const auto again = formats::named_thing(thing.written());
            REQUIRE(again);
            CHECK(again->place() == thing.place());
        }
    }
    // The word for several of them, and only where there is one.
    CHECK(formats::several_of(*formats::named_thing("weapon:3"))->written() == "weapons:3");
    CHECK(formats::several_of(*formats::named_thing("hull:5"))->written() == "hulls:5");
    CHECK_FALSE(formats::several_of(*formats::named_thing("weapons:3")));
    CHECK_FALSE(formats::several_of(*formats::named_thing("building:3")));
}
