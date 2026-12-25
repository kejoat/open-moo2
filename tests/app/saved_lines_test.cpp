// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What waits for a colony and which ships explore, out of a save (#1064): one entry for each, the last one counts.
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/save/sidecar.hpp"

using namespace openmoo2;

TEST_CASE("saved lines: a colony waits for one list, a ship explores once (#1064)", "[app][build-lists][scouts]") {
    app::Session session;
    session.sidecar = save::Sidecar{};
    for (int k = 0; k < 5000; ++k) {
        session.sidecar->build_waits.emplace_back("0 7 5");
        session.sidecar->scouts.emplace_back(std::format("0 12 {}", k));
    }
    session.sidecar->build_waits.insert(session.sidecar->build_waits.end(), {"no line", "1 7 6", "0 8 6", "0 7 6 5"});
    session.sidecar->scouts.insert(session.sidecar->scouts.end(), {"no line", "1 12 4", "0 13 5"});

    app::restore_build_waits(session);
    REQUIRE(session.build_waits.size() == 3);
    CHECK(session.build_waits[0] == BuildWait{.empire = 0, .colony = 7, .items = {6, 5}});
    CHECK(session.build_waits[1] == BuildWait{.empire = 1, .colony = 7, .items = {6}});
    CHECK(session.build_waits[2] == BuildWait{.empire = 0, .colony = 8, .items = {6}});

    app::restore_scouts(session);
    REQUIRE(session.scouts.size() == 3);
    CHECK(session.scouts[0].name == 4999);
    CHECK(session.scouts[1].empire == 1);
    CHECK(session.scouts[2].ship == 13);
}
