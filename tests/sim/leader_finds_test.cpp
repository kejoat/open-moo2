// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Three faults of the original about leaders (#1424 to #1426): without the switch as in the original, with it the
// documented repair. The debt that dismisses the dead (#1423) is played in tests/save/leader_debt_game_test.cpp.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_windows.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kKind = 0x23, kPlace = 0x35, kTravel = 0x37, kNewLevel = 0x38, kStatus = 0x39, kEmployer = 0x3A;
constexpr int kIdle = 0, kPosted = 1, kDead = 0xFE, kFree = 0xFF, kNobody = 0xFF;
constexpr int kOut = 0x24, kControl = 0x28, kPending = 0x5A1, kRescue = 0x1CA, kPerson = 100, kComputer = 3;
constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65, kShipSpeed = 0x6C, kShipOfficer = 0x74;

// The classic rules with these switches on, on the heap (issue #232).
std::unique_ptr<TurnRules> with(const std::vector<std::string>& ids) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    auto out = std::make_unique<TurnRules>(*rules);
    apply_rule_fixes(*out, ids);
    return out;
}

// Turn 200, all leaders of both kinds free; empire 0 is a person, the others are computer players.
std::unique_ptr<LeaderState> free_leaders(int empires) {
    auto out = std::make_unique<LeaderState>();
    LeaderState& s = *out;
    s.num_players = empires;
    s.stardate = 35200;
    s.rng.set_seed(0x51AFE5U);
    for (int l = 0; l < s.leaders.count(); ++l) {
        s.leaders.w8(l, kKind, l % 2);
        s.leaders.w8(l, kStatus, kFree);
        s.leaders.w8(l, kEmployer, kNobody);
        s.leaders.w16(l, kPlace, -1);
    }
    for (int p = 0; p < s.players.count(); ++p) {
        s.players.w8(p, kPending, 0xFF);
        s.players.w8(p, kControl, p == 0 ? kPerson : kComputer);
    }
    return out;
}

// The leader whose new level the window after a turn would tell the person of.
bool tells_of(const LeaderState& s, int lid) {
    const auto ts = std::make_unique<TurnState>();
    ts->num_players = s.num_players;
    ts->players = s.players;
    ts->leaders = s.leaders;
    const auto told = next_leader_level(*ts, 0);
    return told.has_value() && *told == lid;
}

// How many leaders name one of the first two empires.
int with_the_beaten(const LeaderState& s) {
    int n = 0;
    for (int l = 0; l < s.leaders.count(); ++l) {
        const int employer = s.leaders.i8(l, kEmployer);
        n += employer == 0 || employer == 1 ? 1 : 0;
    }
    return n;
}

// The leaders' part of `n` turns.
void turns(LeaderState& s, const TurnRules& r, int n) {
    for (int k = 0; k < n; ++k) {
        ++s.stardate;
        Leaders(s, r.leaders).turn();
    }
}

// One empire, one star; ship 1 is in flight, with `rescue` ship 0 flies with it and takes the officers of lost ships.
std::unique_ptr<TurnState> flight(bool rescue) {
    auto out = std::make_unique<TurnState>();
    TurnState& t = *out;
    t.rng.set_seed(7919U);
    t.stardate = 35010;
    t.num_players = 2;
    t.num_stars = 1;
    t.num_ships = 2;
    t.galaxy_width = 506;
    t.galaxy_height = 400;
    t.map_scale = 10;
    for (int p = 0; p < kPlayerSlotCount; ++p) {
        t.players.w8(p, 0xE72, 0xFF);  // nobody has a master
    }
    t.players.w8(0, kControl, kPerson);
    t.players.w8(0, kRescue, rescue ? 3 : 0);
    for (int o = 0; o < 5; ++o) {
        t.stars.w16(0, 0x4A + 2 * o, 0xFFFF);
    }
    for (int i = 0; i < kShipSlotCount; ++i) {
        t.ships.w8(i, kShipOwner, i < 2 ? 0 : 8);
        t.ships.w8(i, kShipMode, i == 1 || (i == 0 && rescue) ? 1 : i == 0 ? 0 : 5);
        t.ships.w16(i, kShipOfficer, 0xFFFF);
    }
    for (int i = 0; i < 2; ++i) {
        t.ships.w16(i, kShipStar, 500);
        t.ships.w8(i, kShipSpeed, 4);
    }
    return out;
}

// Only step 28, what the running events do.
bool run_events(TurnState& t, const TurnRules& rules) {
    TurnHooks hooks;
    for (int step = 1; step <= kTurnStepCount; ++step) {
        if (step != 28) {
            hooks.replace[static_cast<std::size_t>(step)] = [](TurnState&) {};
        }
    }
    return run_turn(t, rules, hooks).ok;
}

}  // namespace

TEST_CASE("leader finds: a level gained elsewhere is no news for the new employer (#1424)", "[sim][leaders][fixes]") {
    for (const bool fixed : {false, true}) {
        CAPTURE(fixed);
        const auto r = fixed ? with({"fix.leaders.only_serving"}) : with({});
        const auto state = free_leaders(2);
        LeaderState& s = *state;
        Leaders l(s, r->leaders);
        // He serves the computer empire until he rises, then a debt ends it.
        const int lid = l.offer_make(1);
        REQUIRE(lid >= 0);
        l.commit(lid, 1, true);
        for (int k = 0; k < 500 && s.leaders.u8(lid, kNewLevel) == 0; ++k) {
            l.experience_pass();
        }
        REQUIRE(s.leaders.u8(lid, kNewLevel) != 0);
        l.release(lid);
        // Later he offers himself to the person, who hires him.
        int offered = -1;
        for (int k = 0; k < 2000 && offered != lid; ++k) {
            offered = l.offer_make(0);
            if (offered >= 0 && offered != lid) {
                l.release(offered);
            }
        }
        REQUIRE(offered == lid);
        l.commit(lid, 0, true);
        CHECK(tells_of(s, lid) == !fixed);
        // What he learns from now on is news.
        for (int k = 0; k < 500 && s.leaders.u8(lid, kNewLevel) == 0; ++k) {
            l.experience_pass();
        }
        CHECK(tells_of(s, lid));
    }
}

TEST_CASE("leader finds: nobody offers himself to a beaten empire (#1425)", "[sim][leaders][fixes]") {
    const auto off = with({});
    const auto on = with({"fix.leaders.no_offers_to_fallen"});
    // Empire 0 was played by a person, empire 1 by a computer player; two more go on.
    const auto game = free_leaders(4);
    game->players.w8(0, kOut, 1);
    game->players.w8(1, kOut, 1);
    const auto repaired = std::make_unique<LeaderState>(*game);
    turns(*game, *off, 200);
    CHECK(with_the_beaten(*game) > 8);
    turns(*repaired, *on, 200);
    CHECK(with_the_beaten(*repaired) == 0);
    // No random number is used for them.
    const auto seed = repaired->rng.seed();
    Leaders(*repaired, on->leaders).offer_roll(0);
    Leaders(*repaired, on->leaders).offer_roll(1);
    CHECK(repaired->rng.seed() == seed);
    // Switched on in a running game: who was lost is free at once, who is on a list goes when his time is over.
    turns(*game, *on, 1);
    for (int l = 0; l < game->leaders.count(); ++l) {
        CHECK_FALSE((game->leaders.u8(l, kStatus) == kFree && game->leaders.i8(l, kEmployer) == 0));
    }
    turns(*game, *on, 31);
    CHECK(with_the_beaten(*game) == 0);
}

TEST_CASE("leader finds: who has left does not come back with the ship an event takes (#2072)",
          "[sim][leaders][fixes]") {
    constexpr int kOfficer = 4, kLostInFlight = 26;
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        const auto rules =
            with(repaired ? std::vector<std::string>{"fix.leaders.gone_stays_gone"} : std::vector<std::string>{});
        const auto state = flight(true);  // two ships in flight, the empire can rescue an officer
        TurnState& t = *state;
        t.events.w8(kLostInFlight, 0, 0);
        t.events.w8(kLostInFlight, 1, 2);
        t.events.w16(kLostInFlight, 3, 0xFFFF);
        t.events.w16(kLostInFlight, 5, 0xFFFF);
        const auto look = std::make_unique<TurnState>(t);
        REQUIRE(run_events(*look, *rules));
        const int lost = look->ships.u8(0, kShipMode) == 8 ? 0 : 1;
        t.leaders.w8(kOfficer, kStatus, kFree);  // he is nobody's, but the ship of an old save still names him
        t.leaders.w8(kOfficer, kEmployer, kNobody);
        t.leaders.w16(kOfficer, kPlace, lost);
        t.ships.w16(lost, kShipOfficer, kOfficer);
        REQUIRE(run_events(t, *rules));
        REQUIRE(t.ships.u8(lost, kShipMode) == 8);
        CHECK(t.leaders.u8(kOfficer, kStatus) == (repaired ? kFree : kPosted));
        CHECK(t.ships.i16(1 - lost, kShipOfficer) == (repaired ? -1 : kOfficer));
    }
}

TEST_CASE("leader finds: an officer on his way does not die with the ship an event takes (#1426)",
          "[sim][leaders][fixes]") {
    constexpr int kOfficer = 4, kDestroyed = 8, kLostInFlight = 26;
    const auto off = with({});
    const auto on = with({"fix.leaders.traveller_survives"});
    for (const int kind : {kDestroyed, kLostInFlight}) {
        for (const bool fixed : {false, true}) {
            for (const bool on_the_way : {false, true}) {
                for (const bool rescue : {false, true}) {
                    CAPTURE(kind, fixed, on_the_way, rescue);
                    const auto state = flight(rescue);
                    TurnState& t = *state;
                    t.events.w8(kind, 0, 0);
                    t.events.w8(kind, 1, kind == kDestroyed ? 1 : 2);
                    t.events.w16(kind, 3, kind == kDestroyed ? 1 : 0xFFFF);
                    t.events.w16(kind, 5, 0xFFFF);
                    // The event draws among the ships in flight: he goes to the one it takes.
                    const auto look = std::make_unique<TurnState>(t);
                    REQUIRE(run_events(*look, *off));
                    const int lost = look->ships.u8(0, kShipMode) == 8 ? 0 : 1;
                    t.leaders.w8(kOfficer, kStatus, kPosted);
                    t.leaders.w8(kOfficer, kEmployer, 0);
                    t.leaders.w8(kOfficer, kTravel, on_the_way ? 3 : 0);
                    t.leaders.w16(kOfficer, kPlace, lost);
                    t.ships.w16(lost, kShipOfficer, kOfficer);
                    REQUIRE(run_events(t, fixed ? *on : *off));
                    REQUIRE(t.ships.u8(lost, kShipMode) == (kind == kDestroyed ? 5 : 8));
                    const int status = t.leaders.u8(kOfficer, kStatus);
                    if (fixed && on_the_way) {
                        CHECK(status == kIdle);
                        CHECK(t.leaders.i8(kOfficer, kEmployer) == 0);
                        CHECK(t.leaders.i16(kOfficer, kPlace) == -1);
                        CHECK(t.leaders.u8(kOfficer, kTravel) == 0);
                        CHECK(t.ships.i16(1 - lost, kShipOfficer) == -1);
                    } else if (kind == kLostInFlight && rescue) {
                        CHECK(status == kPosted);
                        CHECK(t.ships.i16(1 - lost, kShipOfficer) == kOfficer);
                    } else {
                        CHECK(status == kDead);
                    }
                    if (kind == kDestroyed) {  // the news name him only when he is lost
                        CHECK(t.events.i16(kind, 5) == (fixed && on_the_way ? -1 : kOfficer));
                    }
                }
            }
        }
    }
}
