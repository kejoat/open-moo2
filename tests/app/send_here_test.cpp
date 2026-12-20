// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// When a ship sent from the planets list settles at once (#313, docs/re/planets-list.md "Sending ships"). No game data.
#include "../../src/app/src/send_here.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("app: a ship sent to a planet of its own star settles at once in the Remake only", "[app][planets]") {
    save::SaveFile file;
    file.ships.resize(3);
    file.ships[1].mode = 0;
    file.ships[1].star_or_trip = 7;
    file.ships[2].mode = 1;  // on its way: 500 + star
    file.ships[2].star_or_trip = 507;

    CHECK(app::send_settles_here(file, 1, 7, false));
    CHECK_FALSE(app::send_settles_here(file, 1, 7, true));   // Classic: the course is laid, nothing settles
    CHECK_FALSE(app::send_settles_here(file, 1, 8, false));  // another star: a real trip
    CHECK_FALSE(app::send_settles_here(file, 2, 7, false));  // not in orbit
    CHECK_FALSE(app::send_settles_here(file, 9, 7, false));  // no such ship
}
