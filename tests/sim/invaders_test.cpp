// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the invaders' turn (turn step 3, issue #192) on synthetic states: the live values of docs/re/rule-tables.md
// 2.1i and the rules by hand. No game data; the parity with the original is in turn_steps_test.cpp (data-gated).
#include "openmoo2/sim/invaders.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <iterator>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

const TurnRules& rules() {
    static const TurnRules r = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto t = TurnRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return *t;
    }();
    return r;
}

// Short for the invaders' rules.
const InvaderRules& ir() {
    return rules().small.invaders;
}

// Three empires with a colony each at star 0, 1 and 2; empire 0 is the weakest.
TurnState world() {
    TurnState t;
    t.rng.set_seed(0x2468ACE1U);
    t.num_players = 3;
    t.num_stars = 3;
    t.num_colonies = 3;
    t.difficulty = 2;
    t.options.invader_attacks = 1;
    t.options.civilization_level = 1;
    t.stardate = 35000;
    constexpr std::array<int, 3> kPopulation{5, 15, 25};
    for (int k = 0; k < 3; ++k) {
        for (int o = 0; o < 5; ++o) {
            t.stars.w16(k, 0x4A + 2 * o, 0xFFFF);
        }
        t.stars.w16(k, 0x4A, 10 + k);
        t.planets.w16(10 + k, 0, k);
        t.planets.w8(10 + k, 2, k);
        t.colonies.w8(k, 0, k);
        t.colonies.w16(k, 2, 10 + k);
        t.players.w16(k, 0xA6, kPopulation[static_cast<std::size_t>(k)]);
    }
    return t;
}

}  // namespace

TEST_CASE("invaders: income and buying follow the observed turns", "[sim][invaders]") {
    InvaderState s;
    for (int turn = 1; turn < 125; ++turn) {
        invader_economy(s, ir(), turn, 1, 2);
    }
    CHECK(s == [] {
        InvaderState empty;
        empty.prices = InvaderPrices{ir().cost, ir().max_offense, false};
        return empty;
    }());
    invader_economy(s, ir(), 125, 1, 2);
    CHECK(s.offense_points == 1);
    CHECK(s.defense_points == 1);
    invader_economy(s, ir(), 150, 1, 2);  // 1 + 2 = 3 points: one small ship (2)
    CHECK(s.offense_points == 1);
    CHECK(s.built[0] == 1);
    CHECK(s.defense_points == 3);
    CHECK(s.defense[0] == 0);  // no small ships at their home
}

TEST_CASE("invaders: small ships are bought in the first 100 turns only, medium ones in an advanced game first",
          "[sim][invaders]") {
    InvaderState late;
    late.offense_points = 7;
    invader_economy(late, ir(), 201, 1, 2);
    CHECK(late.built[0] == 0);
    CHECK(late.built[1] == 1);
    CHECK(late.offense_points == 2);
    InvaderState advanced;
    advanced.offense_points = 7;
    invader_economy(advanced, ir(), 3, 2, 2);
    CHECK(advanced.built[0] == 0);
    CHECK(advanced.built[1] == 1);
}

TEST_CASE("invaders: the first ship of size 4 cuts the costs on the two hardest levels, reached maxima are cleared",
          "[sim][invaders]") {
    InvaderState s;
    s.offense_points = 400;
    s.defense_points = 0;
    invader_economy(s, ir(), 301, 1, 3);
    CHECK(s.built == std::array<std::int16_t, kInvaderSizes>{0, 0, 3, 2, 2, 0, 0, 0, 0});
    // 3 x 12 + 2 x 30 + 75 + 67
    CHECK(s.offense_points == 400 - 238);
    REQUIRE(s.prices.has_value());
    CHECK(s.prices->cost[4] == 67);
    CHECK(s.prices->cost[0] == 1);
    CHECK(s.prices->max_offense[2] == 0);
    CHECK(s.prices->max_offense[3] == 2);
    s.built[2] = 0;  // lost ships of a cleared size are not built again while the program runs
    invader_economy(s, ir(), 302, 1, 3);
    CHECK(s.built[2] == 0);
    InvaderState easy;
    easy.offense_points = 400;
    invader_economy(easy, ir(), 301, 1, 2);
    CHECK(easy.prices->cost[4] == 75);
}

TEST_CASE("invaders: the attack test compares the forces, the counter rises while ships wait", "[sim][invaders]") {
    Rng rng;
    rng.set_seed(1);
    std::vector<Draw> log;
    rng.set_log(&log);
    InvaderState s;
    CHECK_FALSE(invader_attack_due(s, ir(), rng));
    CHECK(log.empty());  // nothing built: the counter stays 0
    s.built[0] = 1;
    s.defense_points = 20;
    CHECK_FALSE(invader_attack_due(s, ir(), rng));  // 4 x 2 < 22
    CHECK(s.pressure == 0);
    s.defense_points = 1;
    static_cast<void>(invader_attack_due(s, ir(), rng));
    CHECK(s.pressure == 1);
    REQUIRE(log.size() == 1);
    CHECK(log[0].n == 200);
    s.pressure = 198;
    CHECK(invader_attack_due(s, ir(), rng));  // 199 + 1 of 200: certain
    s.deployed[0] = 1;
    s.pressure = 0;
    CHECK_FALSE(invader_attack_due(s, ir(), rng));
    CHECK(s.pressure == 0);
}

TEST_CASE("invaders: the weakest empire is spared, the target is a star of the victim", "[sim][invaders]") {
    TurnState t = world();
    std::array<int, 3> hits{};
    for (int k = 0; k < 500; ++k) {
        ++hits[static_cast<std::size_t>(invader_victim(t, ir()))];
    }
    CHECK(hits[0] == 0);
    CHECK(hits[1] > 50);  // (15 - 5)^2 against (25 - 5)^2: one in five
    CHECK(hits[1] < 160);
    t.players.w8(2, 0x24, 1);
    t.players.w8(0, 0x24, 1);
    CHECK(invader_victim(t, ir()) == 1);  // the only empire left
    CHECK(invader_target_star(t, 1) == 1);
    t.colonies.w8(1, 6, 1);  // an outpost is no target
    CHECK(invader_target_star(t, 1) == -1);
}

TEST_CASE("invaders: a wave sends the largest ships first, at most six", "[sim][invaders]") {
    TurnState t = world();
    t.stardate = 35001;
    InvaderState& s = t.invaders;
    s.built = {4, 4, 0, 1, 0, 0, 0, 0, 0};
    s.deployed[0] = 1;
    s.pressure = 250;
    std::vector<std::array<int, 3>> ships;
    const auto place = [&ships](int size, int leader, int star) {
        ships.push_back({size, leader, star});
        return 100 + static_cast<int>(ships.size());
    };
    REQUIRE(invader_turn(t, ir(), place));
    REQUIRE(ships.size() == 6);
    CHECK(ships[0][0] == 3);
    CHECK(ships[0][1] == -1);
    CHECK(ships[1][0] == 1);
    CHECK(ships[1][1] == 101);  // at the place of the first
    CHECK(ships[5][0] == 0);
    CHECK(s.deployed == std::array<std::int16_t, kInvaderSizes>{2, 4, 0, 1, 0, 0, 0, 0, 0});
    CHECK(s.pressure == 0);
    CHECK(s.last_attack == 35001);

    TurnState full = world();
    full.invaders.built[0] = 1;
    full.invaders.pressure = 250;
    CHECK_FALSE(invader_turn(full, ir(), [](int, int, int) { return -1; }));  // no free ship slot
    CHECK(full.invaders.pressure == 0);
    CHECK(full.invaders.last_attack == 0);
    CHECK(full.invaders.deployed[0] == 0);

    TurnState off = world();
    off.options.invader_attacks = 0;
    off.stardate = 35125;
    CHECK_FALSE(invader_turn(off, ir(), place));
    CHECK(off.invaders == InvaderState{});
}

TEST_CASE("invaders: the designs carry their size, owner and the device of the difficulty", "[sim][invaders]") {
    const auto small = invader_design(kLayout8, 0, 2, "abc", &rules().design);
    CHECK(small[0] == 'a');
    CHECK(small[0x10] == 0);
    CHECK(small[0x5D] == 8);
    CHECK(small[0x5E] + 256 * small[0x5F] == 500);
    CHECK(small[0x17] == 0x80);
    CHECK(small[0x18] == 0);
    CHECK(small[0x1A] == 1);
    CHECK(small[0x1C] == 4);
    CHECK(small[0x1E] == 2);
    const auto hard = invader_design(kLayout8, 0, 3, "abc", &rules().design);
    CHECK(hard[0x18] == 2);  // device 9
    const auto large = invader_design(kLayout8, 4, 0, "", nullptr);
    CHECK(large[0x1C + 8 * 7] == 0x25);
    CHECK(large[0x1E + 8 * 7] == 12);
    CHECK(large[0x60] == 0);
}

TEST_CASE("invaders: losses and returns change the counters, never below 0", "[sim][invaders]") {
    InvaderState s;
    s.defense[2] = 2;
    s.built[2] = 1;
    s.deployed[2] = 1;
    invader_ship_lost(s, 2, true);  // a ship kept for attacks takes its place
    CHECK(s.defense[2] == 2);
    CHECK(s.built[2] == 0);
    CHECK(s.deployed[2] == 1);
    invader_ship_lost(s, 2, false);
    CHECK(s.built[2] == 0);
    CHECK(s.deployed[2] == 0);
    invader_ship_home(s, 2);
    CHECK(s.deployed[2] == 0);
    s.deployed[1] = 3;
    invader_ship_home(s, 1);
    CHECK(s.deployed[1] == 2);
}

// The turns in which a wave leaves. `lost`: every wave is destroyed, else all its ships come home 15 turns later.
namespace {

std::vector<int> waves(const InvaderRules& r, int civilization, int difficulty, bool lost, int turns) {
    InvaderState s;
    Rng rng;
    rng.set_seed(0x1357U);
    std::vector<int> out;
    std::array<std::int16_t, kInvaderSizes> away{};
    int back = -1;
    for (int turn = 1; turn <= turns; ++turn) {
        invader_economy(s, r, turn, civilization, difficulty);
        if (turn == back) {
            for (int size = 0; size < kInvaderSizes; ++size) {
                for (int n = away.at(static_cast<std::size_t>(size)); n > 0; --n) {
                    if (lost) {
                        invader_ship_lost(s, size, false);
                    } else {
                        invader_ship_home(s, size);
                    }
                }
            }
            away = {};
        }
        if (!invader_attack_due(s, r, rng)) {
            continue;
        }
        out.push_back(turn);
        s.pressure = 0;
        int places = r.wave_ships;
        for (std::size_t k = kInvaderSizes; k-- > 0;) {
            for (; places > 0 && s.built.at(k) > s.deployed.at(k); --places) {
                ++s.deployed.at(k);
                ++away.at(k);
            }
        }
        back = turn + 15;
    }
    return out;
}

}  // namespace

TEST_CASE("invaders: with the repair their attacks never end, and nothing changes before (#2116)",
          "[sim][invaders][fixes]") {
    static constexpr int kTurns = 8000, kSameUntil = 450, kLastBefore = 1150;
    constexpr int kQuiet = 2000, kLongestGap = 300;
    InvaderRules repaired = ir();
    repaired.fix_waves_go_on = true;
    for (int civilization = 0; civilization < 3; ++civilization) {
        for (int difficulty = 0; difficulty < 5; ++difficulty) {
            for (const bool lost : {false, true}) {
                CAPTURE(civilization, difficulty, lost);
                const std::vector<int> original = waves(ir(), civilization, difficulty, lost, kTurns);
                const std::vector<int> goes_on = waves(repaired, civilization, difficulty, lost, kTurns);
                // The original's longest quiet time: its beginning and length. The points pass 32,767 at its end, count
                // as below zero and stop nothing any more.
                const auto longest = [](std::vector<int> all) {
                    all.push_back(kTurns);
                    std::pair<int, int> most{0, 0};
                    for (std::size_t k = 1; k < all.size(); ++k) {
                        most = all[k] - all[k - 1] > most.second ? std::pair{all[k - 1], all[k] - all[k - 1]} : most;
                    }
                    return most;
                };
                REQUIRE_FALSE(original.empty());
                const auto [from, quiet] = longest(original);
                CHECK(from > kSameUntil);
                CHECK(from < kLastBefore);
                CHECK(quiet > kQuiet);
                CHECK(longest(goes_on).second < kLongestGap);
                const auto early = [](const std::vector<int>& all) {
                    std::vector<int> v;
                    std::ranges::copy_if(all, std::back_inserter(v), [](int turn) { return turn <= kSameUntil; });
                    return v;
                };
                CHECK(early(goes_on) == early(original));
            }
        }
    }
}

// What the monsters page of the website says (#2329).
TEST_CASE("rules pages: how much a person counts for the invaders on each level", "[sim][invaders]") {
    CHECK(ir().human_weight_pct == std::array<std::int32_t, 5>{10, 20, 100, 150, 300});
    CHECK(ir().lucky_divisor == 3);
}
