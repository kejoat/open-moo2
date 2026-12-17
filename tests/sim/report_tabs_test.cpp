// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The race report's technology lists: known applications only, in the table's order, no empty category
// (docs/re/diplomacy-report.md "Which technologies each tab lists").
#include "openmoo2/sim/report_tabs.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/sim/turn.hpp"

using namespace openmoo2::sim;

TEST_CASE("report tabs: only known applications, in the table's order, without empty categories", "[report]") {
    RecordTable players{kPlayerRecord, kPlayerSlotCount};
    for (const int app : {189, 109, 41, 166, 101, 145, 32, 1}) {
        players.w8(2, 0x117 + app, 3);
    }
    players.w8(2, 0x117 + 69, 1);  // selectable, not known: not listed
    const auto achievements = report_tab(players, 2, 0);
    REQUIRE(achievements.size() == 4);
    CHECK(achievements[0].heading == 1);
    CHECK(achievements[0].techs == std::vector<std::uint8_t>{189, 109, 41});
    CHECK(achievements[1].heading == 2);
    CHECK(achievements[1].techs == std::vector<std::uint8_t>{166});
    CHECK(achievements[2].heading == 4);  // the category 3 and 5 have nothing known and are left out
    CHECK(achievements[2].techs == std::vector<std::uint8_t>{101, 145});
    CHECK(achievements[3].heading == 0);
    CHECK(achievements[3].techs == std::vector<std::uint8_t>{32});
    // the same empire's other tabs: application 1 is in the last category of the equipment tab
    CHECK(report_tab(players, 2, 1).empty());
    const auto equipment = report_tab(players, 2, 3);
    REQUIRE(equipment.size() == 1);
    CHECK(equipment[0].heading == 25);
    CHECK(equipment[0].techs == std::vector<std::uint8_t>{1});
    // another empire knows nothing; a tab that does not exist lists nothing
    CHECK(report_tab(players, 3, 0).empty());
    CHECK(report_tab(players, 2, 4).empty());
    CHECK(report_tab(players, -1, 0).empty());
}
