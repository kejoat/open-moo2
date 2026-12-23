// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The trip planner's arrival times and refusals on a small synthetic galaxy (docs/re/fleet-movement.md): one empire
// with a colony at star 0, speed 2 parsecs per turn, ship range 4.
#include "openmoo2/save/trip_planner.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/save/planets_list.hpp"

using namespace openmoo2;

namespace {

// Three made-up stars.
save::SaveFile galaxy() {
    save::SaveFile s;
    s.star_count = 3;
    s.stars.resize(3);
    s.player_count = 1;
    s.players.resize(1);
    s.ships.resize(1);
    s.stars[0].x = 300;
    s.stars[0].y = 300;
    s.stars[1].x = 390;  // 3 parsecs east of star 0
    s.stars[1].y = 300;
    s.stars[2].x = 900;  // 20 parsecs east: far outside the range 4
    s.stars[2].y = 300;
    for (auto& star : s.stars) {
        star.raw.fill(0);
        star.raw[0x29] = 0xFF;  // no wormhole
    }
    s.stars[0].raw[0x38] = 1;  // empire 0 has a colony at star 0
    s.players[0].raw[save::kPlayerSpeedOffset] = 2;
    s.players[0].raw[save::kPlayerShipRangeOffset] = 4;
    s.ships[0].mode = 0;
    s.ships[0].owner = 0;
    s.ships[0].x = 300;
    s.ships[0].y = 300;
    return s;
}

}  // namespace

TEST_CASE("trip planner: a trip takes the turns of one-parsec-per-step moves at the empire's speed",
          "[save][planets]") {
    const save::SaveFile s = galaxy();
    const save::TripPlan here = save::plan_trip(s, 0, 0);
    CHECK(here.ok);
    CHECK(here.eta == 0);
    const save::TripPlan near = save::plan_trip(s, 0, 1);
    CHECK(near.ok);
    CHECK(near.eta == 2);  // 2 parsecs the first turn, the last one the second
}

TEST_CASE("trip planner: a star outside the supply range is refused, an ally's supply counts", "[save][planets]") {
    save::SaveFile s = galaxy();
    const save::TripPlan far = save::plan_trip(s, 0, 2);
    CHECK_FALSE(far.ok);
    CHECK(far.out_of_range);
    CHECK(far.eta == save::kNoEta);
    // a second empire with a colony at star 2 and an alliance (treaty state 2) puts it in range
    s.player_count = 2;
    s.players.resize(2);
    s.players[1].raw[save::kPlayerShipRangeOffset] = 4;
    s.stars[2].raw[0x38] = 2;
    s.players[0].raw[save::kPlayerTreatyOffset + 1] = 2;
    CHECK(save::plan_trip(s, 0, 2).ok);
}

TEST_CASE("trip planner: a lane marked blocked refuses the trip, a ship without a drive cannot leave",
          "[save][planets]") {
    save::SaveFile s = galaxy();
    s.stars[0].raw[0x1F] = 1U << 1;  // the lane from star 0 to star 1 passes a black hole
    const save::TripPlan blocked = save::plan_trip(s, 0, 1);
    CHECK(blocked.blocked);
    CHECK_FALSE(blocked.ok);
    s = galaxy();
    s.players[0].raw[save::kPlayerSpeedOffset] = 0;
    const save::TripPlan stuck = save::plan_trip(s, 0, 1);
    CHECK(stuck.no_drive);
    CHECK_FALSE(stuck.ok);
}
