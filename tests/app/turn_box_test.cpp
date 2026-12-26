// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleet panel over TURN (#1396): it stays with the ships it showed. The three splits were seen in the original on
// 2026-12-26 (docs/re/fleet-panel.md "Over TURN"). No game data.
#include "../../src/app/src/turn_box.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("fleet panel: over TURN it stays with the ships it showed last, in both modes (#1396)", "[app][fleet]") {
    for (const bool remake : {false, true}) {
        CAPTURE(remake);
        app::ShownFleet shown{.icon = 3, .ship = std::uint16_t{40}, .follow = remake};
        CHECK(shown.over_turn().fleet);
        CHECK(shown.over_turn().number == 40);  // no order yet
        // The first ship was sent and the panel shows the ones that stay.
        shown.show(4, 41);
        CHECK(shown.over_turn().number == 41);
        // Another one was sent and the panel shows that one.
        shown.show(5, 44);
        CHECK(shown.icon == 5);
        CHECK(shown.over_turn().number == 44);
        // Within the turn Classic comes back to the fleet as it was opened (#1250).
        CHECK(shown.ship == (remake ? std::uint16_t{44} : std::uint16_t{40}));
    }
}
