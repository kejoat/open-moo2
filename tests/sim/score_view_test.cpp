// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The icon rows of the score screen (docs/re/hall-of-fame.md "Icon rows").
#include "openmoo2/sim/score_view.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <vector>

using namespace openmoo2::sim;

namespace {

constexpr int kRaceId = 0x25, kEliminated = 0x1F2, kCaptured = 0x202, kWar = 0x60F;
constexpr int kOwner = 0, kPop = 0x0A, kJobs = 0x0C;

// Colony 0 belongs to empire 1, colony 1 to empire 0 (the one of the score); empire k has race 3 + k.
TurnState small_game(int people) {
    TurnState s;
    s.num_players = 4;
    s.num_colonies = 2;
    for (int k = 0; k < 4; ++k) {
        s.players.w8(k, kRaceId, 3 + k);
    }
    s.colonies.w8(0, kOwner, 1);
    s.colonies.w8(0, kPop, 1);
    s.colonies.w16(0, kJobs, 0x301);  // a scientist of empire 1
    s.colonies.w8(1, kOwner, 0);
    s.colonies.w8(1, kPop, people);
    s.colonies.w8(1, kPop + 1, 2);  // the byte after the population is another field
    for (int k = 0; k < people; ++k) {
        s.colonies.w16(1, kJobs + 4 * k, k < 3 ? 0x280 : 0x200);  // three workers, the others farmers
    }
    s.rng.set_seed(0x412B17BC);
    return s;
}

// The score view of player 0, with or without the fixes.
ScoreView view_of(const TurnState& s, bool fixed) {
    return make_score_view(s, EndgameRules{}, {}, 0, fixed);
}

}  // namespace

TEST_CASE("score view: the icons per race are in proportion, at most 16", "[sim][score]") {
    std::array<int, kScoreRaces> by_race{};
    CHECK(score_icon_counts(by_race, 0) == std::array<int, kScoreRaces>{});
    by_race[3] = 8;
    CHECK(score_icon_counts(by_race, 8)[3] == 16);  // all 8 people of one race: (8 * 160 / 8 + 5) / 10 = 16 icons
    by_race = {};
    by_race[0] = 6;
    by_race[5] = 2;
    CHECK(score_icon_counts(by_race, 8)[0] == 12);
    CHECK(score_icon_counts(by_race, 8)[5] == 4);
    by_race = {};
    by_race[1] = 1;
    by_race[2] = 100;
    CHECK(score_icon_counts(by_race, 101)[1] == 0);  // a share below a tenth of the row gets no icon
    CHECK(score_icon_counts(by_race, 101)[2] == 16);
}

TEST_CASE("score view: every icon is another inhabitant, then one of the first colony; the fix goes round again",
          "[sim][score]") {
    const TurnState s = small_game(8);
    const ScoreView original = view_of(s, false);
    CHECK(original.people == 8);
    REQUIRE(original.people_icons.size() == 16);
    // The order the original drew in a running game from this state of its generator (inhabitants 4 1 3 2 0 7 6 5).
    std::vector<int> jobs;
    for (int i = 0; i < 8; ++i) {
        jobs.push_back(original.people_icons[static_cast<std::size_t>(i)].job);
    }
    CHECK(jobs == std::vector<int>{0, 1, 0, 1, 1, 0, 0, 0});
    for (std::size_t i = 8; i < 16; ++i) {
        CHECK(original.people_icons[i].race == 4);
        CHECK(original.people_icons[i].job == 2);
    }
    const ScoreView fixed = view_of(s, true);
    REQUIRE(fixed.people_icons.size() == 16);
    CHECK(std::ranges::all_of(fixed.people_icons, [](const PopSight& p) { return p.race == 3; }));
    CHECK(std::ranges::count(fixed.people_icons, 1, &PopSight::job) == 6);  // three workers, twice
    CHECK(s.rng.seed() == 0x412B17BC);
}

TEST_CASE("score view: the captured colonists' races are drawn from the wars and the eliminated empires",
          "[sim][score]") {
    TurnState s = small_game(8);
    s.players.w16(0, kCaptured, 123);
    CHECK(view_of(s, false).captured_icons.empty());  // no war, nobody eliminated: no icon at all
    s.players.w16(0, kEliminated + 2 * 1, 35010);
    s.players.w16(0, kEliminated + 2 * 3, 35012);
    // As recorded in the running original: nine of the first, seven of the other, in ascending order.
    const std::vector<std::uint8_t> row = view_of(s, false).captured_icons;
    CHECK(row == std::vector<std::uint8_t>{4, 4, 4, 4, 4, 4, 4, 4, 4, 6, 6, 6, 6, 6, 6, 6});
    CHECK(view_of(s, true).captured_icons == row);
    s.players.w16(0, kEliminated + 2 * 1, 0);
    s.players.w16(0, kEliminated + 2 * 3, 0);
    s.players.w8(0, kWar + 2, 1);
    s.players.w16(0, kCaptured, 3);
    CHECK(view_of(s, false).captured_icons == std::vector<std::uint8_t>{0, 0, 0});  // the unused places come first
    CHECK(view_of(s, true).captured_icons == std::vector<std::uint8_t>{5, 5, 5});
}
