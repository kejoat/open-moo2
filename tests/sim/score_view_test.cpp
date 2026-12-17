// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The people icons of the score screen (docs/re/hall-of-fame.md).
#include "openmoo2/sim/score_view.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2::sim;

TEST_CASE("score view: the people icons are in proportion, at most 16", "[sim][score]") {
    std::array<int, kScoreRaces> by_race{};
    CHECK(score_people_icons(by_race, 0).empty());
    by_race[3] = 8;
    const auto one = score_people_icons(by_race, 8);
    CHECK(one.size() == 16);  // all 8 people of one race: (8 * 160 / 8 + 5) / 10 = 16 icons
    for (const auto r : one) {
        CHECK(r == 3);
    }
    by_race = {};
    by_race[0] = 6;
    by_race[5] = 2;
    const auto two = score_people_icons(by_race, 8);
    CHECK(two.size() == 16);  // 12 + 4
    CHECK(two.front() == 0);
    CHECK(two.back() == 5);
    by_race = {};
    by_race[1] = 1;
    by_race[2] = 100;
    const auto big = score_people_icons(by_race, 101);
    CHECK(big.size() <= static_cast<std::size_t>(kScoreMaxIcons));
    CHECK(big.front() == 2);  // a share below a tenth of the row gets no icon
}
