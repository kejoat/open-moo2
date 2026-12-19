// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Where a colony or outpost ship goes when its order is undone on the planets list, and the star whose name turn 0
// asks for (docs/re/planets-list.md "Undoing an order", docs/re/new-game.md). No game data.
#include "../../src/app/src/planets_undo.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>

#include "../../src/app/src/home_star.hpp"
#include "openmoo2/save/leaders_screen.hpp"

using namespace openmoo2;

TEST_CASE("app: an undone colonise order sends the ship to its star or the nearest own one", "[app][planets]") {
    auto file = std::make_shared<save::SaveFile>();
    file->stars.resize(4);
    file->planets.resize(4);
    for (std::uint8_t i = 0; i < 4; ++i) {
        file->planets[i].star = i;
    }
    file->players.resize(8);
    file->players[2].raw[save::kPlayerCapitalOffset] = 3;
    file->colonies.resize(2);
    file->colonies[0].owner = 2;
    file->colonies[0].planet = 0;
    file->colonies[1].owner = 2;
    file->colonies[1].planet = 1;
    app::Session session;
    session.save = file;
    session.viewer = 2;
    REQUIRE(app::capital_star(session) == 3);

    sim::PlanetsListShip ship;
    ship.eta = {5, 4, 1, 7};
    ship.star = 2;
    CHECK(app::undo_star(session, ship) == 2);  // it has not left yet
    ship.star = -1;
    CHECK(app::undo_star(session, ship) == 1);  // star 2 is nearer, but not the viewer's
    file->stars[1].raw[0x2A] = 1U << 2;         // blockaded
    CHECK(app::undo_star(session, ship) == 0);
    ship.eta = {255, 255, 1, 7};
    CHECK(app::undo_star(session, ship) == 3);  // no own star in reach: the capital's
    file->players[2].raw[save::kPlayerCapitalOffset] = 0xFF;
    file->players[2].raw[save::kPlayerCapitalOffset + 1] = 0xFF;
    CHECK_FALSE(app::undo_star(session, ship).has_value());
}
