// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The reward for beating the guardian of the special star (issue #260, docs/re/videos.md "Event clips").
#include "openmoo2/sim/battle_film.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kEmpire = 2, kShipOfficer = 0x74;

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

// A state with one guardian ship at a star.
EconomyState with_guardian() {
    EconomyState s;
    s.ships = RecordTable(0x81, 4);
    s.stars = RecordTable(0x71, 2);
    s.leaders = RecordTable(0x3B, 67);
    s.leaders.w8(kGuardianOfficer, 0x39, 0xFF);  // free, and with nobody
    s.leaders.w8(kGuardianOfficer, 0x3A, 0xFF);
    s.num_ships = 4;
    s.stars.w16(0, 0x0F, 250);
    s.stars.w16(0, 0x11, 300);
    s.ships.w8(0, 0x63, kEmpire);
    s.ships.w8(2, 0x63, 9);
    s.ships.w8(2, 0x64, 5);  // beaten
    s.rng.set_seed(12345);
    return s;
}

// What the reward hooks were asked to do.
struct Log {
    std::vector<std::pair<int, int>> gifts{};
    std::vector<int> gained{};
    int officers = 0;
    GuardianRewardCalls calls() {
        GuardianRewardCalls c;
        c.officers = [this](int) { return officers; };
        c.gifts = [this](int leader, int empire) {
            gifts.emplace_back(leader, empire);
            return std::vector<int>{123};
        };
        c.may_get_tech = [this](int, int app) { return std::ranges::find(gained, app) == gained.end(); };
        c.gain_tech = [this](int, int app) { gained.push_back(app); };
        return c;
    }
};

}  // namespace

TEST_CASE("battle film: the window names what the leader brings, with the repair (#828)", "[sim][battles][fixes]") {
    const auto named = [](bool fixed, int officers) {
        EconomyState s = with_guardian();
        Log log;
        log.officers = officers;
        GuardianRewardCalls calls = log.calls();
        calls.name_gifts = fixed;
        return guardian_reward(s, kEmpire, "abcdefg", 4, rules().research, rules().design, calls).techs;
    };
    const std::vector<int> before = named(false, 0);
    std::vector<int> all = before;
    all.insert(all.begin(), 123);
    CHECK(std::ranges::count(before, 123) == 0);
    CHECK(named(true, 0) == all);
    CHECK(named(true, 4) == named(false, 4));  // no leader comes, so the list was complete
}

TEST_CASE("battle film: the guardian's ship and officer join the empire that beat it", "[sim][battles]") {
    EconomyState s = with_guardian();
    Log log;
    const BattleFilm film = guardian_reward(s, kEmpire, "abcdefg", 4, rules().research, rules().design, log.calls());
    CHECK(film.kind == BattleFilm::Kind::guardian_beaten);
    CHECK(film.empire == kEmpire);
    CHECK(film.officer);
    CHECK(s.ships.u8(2, 0) == 'a');
    CHECK(s.ships.u8(2, 0x63) == kEmpire);
    CHECK(s.ships.u8(2, 0x5D) == kEmpire);
    CHECK(s.ships.u8(2, 0x64) == 0);
    CHECK(s.ships.u16(2, 0x65) == 0);
    CHECK(s.ships.u16(2, 0x67) == 250);
    CHECK(s.ships.u16(2, 0x69) == 300);
    CHECK(s.ships.u16(2, 0x74) == kGuardianOfficer);
    CHECK(s.leaders.u8(kGuardianOfficer, 0x39) == 1);
    CHECK(s.leaders.u16(kGuardianOfficer, 0x35) == 2);
    CHECK(s.leaders.u8(kGuardianOfficer, 0x3A) == kEmpire);
    CHECK(log.gifts == std::vector<std::pair<int, int>>{{kGuardianOfficer, kEmpire}});
    // The fixed technology, then three of its field, none twice.
    REQUIRE(film.techs.size() == 4);
    CHECK(film.techs.front() == 0x2F);
    CHECK(film.techs == log.gained);
    auto sorted = film.techs;
    std::ranges::sort(sorted);
    CHECK(std::ranges::adjacent_find(sorted) == sorted.end());
    for (const int app : film.techs) {
        CHECK(rules().research.app_field.at(static_cast<std::size_t>(app)) == 0x4A);
    }
}

TEST_CASE("battle film: with four officers the ship comes without the guardian's", "[sim][battles]") {
    EconomyState s = with_guardian();
    Log log;
    log.officers = 4;
    const BattleFilm film = guardian_reward(s, kEmpire, "abcdefg", 4, rules().research, rules().design, log.calls());
    CHECK_FALSE(film.officer);
    CHECK(s.ships.u8(2, 0x63) == kEmpire);
    CHECK(s.ships.u16(2, 0x74) == 0xFFFF);
    CHECK(s.leaders.u8(kGuardianOfficer, 0x39) == 6);
    CHECK(s.leaders.u16(kGuardianOfficer, 0x35) == 0xFFFF);
    CHECK(s.leaders.u8(kGuardianOfficer, 0x3A) == 0xFF);
    CHECK(log.gifts.empty());
}

TEST_CASE("battle film: the guardian's officer who serves already stays where he is (#2488)", "[sim][battles]") {
    // A campaign brought him along from the map before: on ship 0 of an empire, or in its pool.
    for (const int officers : {1, 4}) {
        for (const int master : {kEmpire, kEmpire + 1}) {
            for (const int place : {0, 0xFFFF}) {
                CAPTURE(officers, master, place);
                EconomyState s = with_guardian();
                Log log;
                log.officers = officers;
                s.leaders.w8(kGuardianOfficer, 0x39, place == 0 ? 1 : 3);
                s.leaders.w8(kGuardianOfficer, 0x3A, master);
                s.leaders.w16(kGuardianOfficer, 0x35, place);
                s.leaders.w16(kGuardianOfficer, 0x24, 321);
                if (place == 0) {
                    s.ships.w16(0, kShipOfficer, kGuardianOfficer);
                }
                const RecordTable before = s.leaders;
                const BattleFilm film =
                    guardian_reward(s, kEmpire, "abcdefg", 4, rules().research, rules().design, log.calls());
                CHECK_FALSE(film.officer);
                CHECK(s.leaders.bytes() == before.bytes());
                CHECK(log.gifts.empty());
                CHECK(s.ships.u8(2, 0x63) == kEmpire);  // the prize comes all the same, without an officer
                CHECK(s.ships.u16(2, kShipOfficer) == 0xFFFF);
                CHECK(s.ships.u16(0, kShipOfficer) == (place == 0 ? kGuardianOfficer : 0));
            }
        }
    }
}

TEST_CASE("battle film: reserving the Guardian's officer keeps only him out of the prize (#2543)",
          "[sim][battles][campaign][classic]") {
    for (const int winner : {0, 1}) {
        for (const bool reserved : {false, true}) {
            auto s = with_guardian();
            reserve_leader(s.players, kGuardianOfficer, reserved);
            const auto before = s.leaders;
            Log log;
            const auto film = guardian_reward(s, winner, "prize", 4, rules().research, rules().design, log.calls());
            CHECK(film.officer == !reserved);
            CHECK(s.ships.u8(2, 0x63) == winner);
            CHECK(s.ships.u16(2, kShipOfficer) == (reserved ? 0xFFFF : kGuardianOfficer));
            if (reserved) {
                CHECK(s.leaders.bytes() == before.bytes());
                CHECK(log.gifts.empty());
            } else {
                CHECK(s.players.marks().empty());
            }
        }
    }
}

TEST_CASE("battle film: the Guardian's officer can join while waiting in the bag", "[sim][battles][campaign]") {
    for (const int winner : {0, 1}) {
        auto s = with_guardian();
        watch_service(s.players, 0);
        Log log;
        REQUIRE(guardian_reward(s, winner, "prize", 4, rules().research, rules().design, log.calls()).officer);
        CHECK(was_hired(s.players, kGuardianOfficer) == (winner == 0));
    }
}

TEST_CASE("battle film: a campaign officer cannot return with the prize ship", "[sim][battles][campaign][classic]") {
    for (const int winner : {0, 1}) {
        for (const int status : {0xFF, 0xFE}) {
            for (const int officers : {0, 4}) {
                for (const unsigned mark : {0U, 1U, 2U}) {
                    CAPTURE(winner, status, officers, mark);
                    auto s = with_guardian();
                    const bool brought = mark != 0;
                    if (brought) {
                        s.players.set_mark(kGuardianAlong, mark);
                    }
                    s.leaders.w8(kGuardianOfficer, 0x39, status);
                    const RecordTable before = s.leaders;
                    Log log;
                    log.officers = officers;
                    const auto film =
                        guardian_reward(s, winner, "prize", 4, rules().research, rules().design, log.calls());
                    const bool joins = !brought && officers < 4;
                    CHECK(film.officer == joins);
                    CHECK(log.gifts.size() == (joins ? 1U : 0U));
                    CHECK(s.ships.u8(2, 0x63) == winner);
                    CHECK(s.ships.u16(2, kShipOfficer) == (joins ? kGuardianOfficer : 0xFFFF));
                    if (brought) {
                        CHECK(s.leaders.bytes() == before.bytes());
                    } else {
                        CHECK(s.players.marks().empty());
                    }
                }
            }
        }
    }
}

TEST_CASE("battle film: an empire that knows every technology of the field gets none", "[sim][battles]") {
    EconomyState s = with_guardian();
    Log log;
    auto calls = log.calls();
    calls.may_get_tech = [](int, int) { return false; };
    const auto seed = s.rng.seed();
    CHECK(guardian_reward(s, kEmpire, "", 4, rules().research, rules().design, calls).techs.empty());
    CHECK(s.rng.seed() == seed);
}
