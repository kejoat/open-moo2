// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The program goes into another round after an import of another copy of the game (#2829).
#include "../../src/app/src/program_rounds.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace openmoo2;

TEST_CASE("program rounds: a campaign dropped during an import from the settings waits for the next round (#2829)",
          "[app][campaign]") {
    app::Options asked;
    asked.settings_screen = true;
    asked.load = "a.omsave";
    int rounds = 0;
    const int code = app::run_rounds(
        asked, [&](const app::Options& options, bool& restart, app::Options& next, app::DroppedFiles& dropped) {
            ++rounds;
            if (rounds == 1) {
                CHECK(options.settings_screen);
                CHECK_FALSE(dropped.waiting());
                dropped.add("a campaign.omcampaign");
                next.data_dir = "the new copy";
                restart = true;
                return 0;
            }
            CHECK(dropped.waiting());  // asked about when the menu is there
            CHECK(options.data_dir == "the new copy");
            CHECK(options.load.empty());
            CHECK_FALSE(options.settings_screen);
            return 7;
        });
    CHECK(rounds == 2);
    CHECK(code == 7);
    // A round that fails is the last one.
    rounds = 0;
    CHECK(app::run_rounds({}, [&](const app::Options&, bool& restart, app::Options&, app::DroppedFiles&) {
              ++rounds;
              restart = true;
              return 1;
          }) == 1);
    CHECK(rounds == 1);
}
