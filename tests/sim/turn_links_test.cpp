// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of what one part of a turn hands to another (issue #172) on synthetic states: the changed race picks, the
// hyperspace flux event, offers for the audience, surrender, absorbed and beaten empires, stolen technologies, what a
// council's votes and a refused ruling do, technologies found at a star. The parity with the original is in
// turn_steps_test.cpp.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <set>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/council_view.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/sim/turn_small.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kElim = 0x24, kController = 0x28, kHuman = 100, kTreasury = 0x32, kTech = 0x117, kContact = 0x584,
              kSpies = 0xE57, kMaster = 0xE72, kNone8 = 0xFF, kNone16 = 0xFFFF;
constexpr int kPicksNow = 0x89F, kPicksNew = 0x8BE, kPicksChanged = 0x8DD, kPicksInUse = 0x8DE, kPicksPerRace = 31;

// The classic turn rules from data/rules.
TurnRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// Two stars with one planet each, a colony of empire `k` on planet `k`; empire 0 is the human.
TurnState two_empires() {
    TurnState t;
    t.rng.set_seed(0x12345678U);
    t.stardate = 35010;
    for (int p = 0; p < kPlayerSlotCount; ++p) {
        t.players.w8(p, kMaster, kNone8);
        t.players.w16(p, 0x29, kNone16);  // no capital
        t.players.w8(p, 0x204, kNone8);   // nobody attacked it
    }
    t.num_players = 2;
    t.players.w8(0, kController, kHuman);
    t.num_stars = t.num_planets = t.num_colonies = 2;
    t.galaxy_width = 506;
    t.galaxy_height = 400;
    t.map_scale = 10;
    for (int s = 0; s < t.num_stars; ++s) {
        t.stars.w16(s, 0x0F, 100 + 300 * s);
        t.stars.w16(s, 0x11, 200);
        t.stars.w8(s, 0x38, s == 0 ? 1 : 2);
        for (int k = 0; k < 8; ++k) {
            t.stars.w8(s, 0x42 + k, kNone8);  // no governor
            t.stars.w8(s, 0x67 + k, kNone8);  // no hand-over mark
        }
        for (int o = 0; o < 5; ++o) {
            t.stars.w16(s, 0x4A + 2 * o, o == 0 ? s : kNone16);
        }
        t.planets.w16(s, 0, s);
        t.planets.w8(s, 2, s);
        t.colonies.w8(s, 0, s);
        t.colonies.w16(s, 2, s);
        t.colonies.w8(s, 0x0A, 1);
        t.colonies.w32(s, 0x0C, s << 4);
    }
    for (int i = 0; i < kLeaderSlotCount; ++i) {
        t.leaders.w8(i, 0x3A, kNone8);
        t.leaders.w16(i, 0x35, kNone16);
    }
    for (int i = 0; i < kShipSlotCount; ++i) {
        t.ships.w8(i, 0x63, 8);  // free slot
        t.ships.w8(i, 0x64, 5);
        t.ships.w16(i, 0x74, kNone16);
    }
    return t;
}

// Runs one turn with only the given step switched on, and those `hooks` replace.
TurnReport run_only(TurnState& t, const TurnRules& rules, int step, TurnHooks hooks = {}) {
    for (int s = 1; s <= kTurnStepCount; ++s) {
        if (s != step && !hooks.replace[static_cast<std::size_t>(s)]) {
            hooks.replace[static_cast<std::size_t>(s)] = [](TurnState&) {};
        }
    }
    return run_turn(t, rules, hooks);
}

}  // namespace

TEST_CASE("turn links: new race picks of a human count one turn after the choice (#172)", "[sim][turn]") {
    TurnState t = two_empires();
    for (int p = 0; p < 2; ++p) {
        for (int k = 0; k < kPicksPerRace; ++k) {
            t.players.w8(p, kPicksNow + k, 1);
            t.players.w8(p, kPicksNew + k, 2);
        }
    }
    t.players.w8(0, kPicksChanged, 1);
    changed_picks_step(t);
    CHECK(t.players.u8(0, kPicksNow) == 1);  // the government stays
    for (int k = 1; k < kPicksPerRace; ++k) {
        CHECK(t.players.u8(0, kPicksNow + k) == 2);
        CHECK(t.players.u8(1, kPicksNow + k) == 1);  // nothing chosen
    }
    CHECK(t.players.u8(0, kPicksInUse) == 1);
    t.players.w8(0, kPicksNow + 5, 9);
    changed_picks_step(t);  // only once
    CHECK(t.players.u8(0, kPicksNow + 5) == 9);
}

TEST_CASE("turn links: a computer empire changes its picks when it knows the technology (#172)", "[sim][turn]") {
    TurnState t = two_empires();
    constexpr int kRepickTech = 62;
    t.players.w8(1, kPicksNew + 3, 2);
    ai_changes_picks(t.players, 1);
    CHECK(t.players.u8(1, kPicksChanged) == 0);
    t.players.w8(1, kTech + kRepickTech, 3);
    ai_changes_picks(t.players, 1);
    CHECK(t.players.u8(1, kPicksNow + 3) == 2);
    CHECK(t.players.u8(1, kPicksChanged) == 1);
}

TEST_CASE("turn links: the flux event's state reaches diplomacy and fleets (#172)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = two_empires();
    constexpr int kFluxSlot = 9;
    t.events.w8(kFluxSlot, 1, 4);
    int seen = -1;
    TurnHooks hooks;
    for (int s = 1; s <= kTurnStepCount; ++s) {
        hooks.replace[static_cast<std::size_t>(s)] = [](TurnState&) {};
    }
    hooks.before_step = [&seen](TurnState& ts, int step) {
        if (step == 1) {
            seen = ts.diplomacy.flux_state;
        }
    };
    REQUIRE(run_turn(t, rules, hooks).ok);
    CHECK(seen == 4);
}

TEST_CASE("turn links: an offer for the audience is kept in both records (#172)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = two_empires();
    DiplomacyState& st = t.diplomacy;
    st.core.players = t.players;
    st.offer_treaty = 0;
    st.offer_tech = 77;
    st.offer_bc = 1200;
    st.offer_star = 1;
    Diplomacy(st, rules.diplomacy, rules.research).write_offer_queue(1, 0);
    for (const auto& [empire, other] : {std::array{0, 1}, std::array{1, 0}}) {
        CHECK(st.core.players.u8(empire, 0x767 + other) == 77);
        CHECK(st.core.players.u16(empire, 0x777 + 2 * other) == 1200);
        CHECK(st.core.players.u16(empire, 0x7B7 + 2 * other) == 1);
    }
}

TEST_CASE("turn links: an empire that serves another one is absorbed in step 23 (#172)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = two_empires();
    constexpr int kMineralTech = 20;
    t.players.w8(1, kMaster, 0);
    t.players.w32(0, kTreasury, 100);
    t.players.w32(1, kTreasury, 40);
    t.players.w8(1, kTech + kMineralTech, 3);
    REQUIRE(run_only(t, rules, kStepAbsorbPass).ok);
    CHECK(t.colonies.u8(1, 0) == 0);
    CHECK(((t.colonies.u8(1, 0x0C) >> 4) & 7) == 0);  // its people serve the new owner
    CHECK(t.players.u8(1, kElim) == 1);
    CHECK(t.players.u8(1, kMaster) == kNone8);
    CHECK(t.players.u32(0, kTreasury) == 140);
    CHECK(t.players.u32(1, kTreasury) == 0);
    CHECK(t.stars.u8(1, 0x14) == 0);  // the map shows the star as empire 0's
}

TEST_CASE("turn links: a star a computer empire gave up in a battle belongs to the attacker one turn later",
          "[sim][turn]") {
    const TurnRules rules = classic_rules();
    constexpr int kMark = 0x67, kOffered = 8, kRange = 0x324, kColonyStars = 0x38;
    TurnState t = two_empires();
    t.stars.w8(1, kMark + 1, kOffered + 0);  // what the battle of the turn before left: empire 1 offers it to empire 0
    t.stars.w8(0, kColonyStars, 3);          // empire 1 has a colony at another star
    t.players.w16(0, kRange, 100);

    TurnState dead = t;
    dead.players.w8(0, kElim, 1);
    REQUIRE(run_only(dead, rules, kStepAiComputeData).ok);
    CHECK(dead.stars.u8(1, kMark + 1) == kNone8);

    TurnState last = t;
    last.stars.w8(0, kColonyStars, 1);  // its only star: refused, the offer is gone
    REQUIRE(run_only(last, rules, kStepAiComputeData).ok);
    CHECK(last.stars.u8(1, kMark + 1) == kNone8);

    // A save between battle and hand-over can carry the offer even in a locked war (#2590).
    for (const int treaty : {3, 6}) {
        CAPTURE(treaty);
        TurnState locked = t;
        locked.players.w8_of(0, dip::kTreaty, 1, treaty);
        locked.players.w8_of(1, dip::kTreaty, 0, treaty);
        lock_treaty(locked.players, 0, 1, 35020);
        REQUIRE(run_only(locked, rules, kStepAiComputeData).ok);
        CHECK(locked.stars.u8(1, kMark + 1) == (treaty == 6 ? kNone8 : 0));
        REQUIRE(run_only(locked, rules, kStepAbsorbPass).ok);
        CHECK(locked.colonies.u8(1, 0) == (treaty == 6 ? 1 : 0));
    }

    REQUIRE(run_only(t, rules, kStepAiComputeData).ok);
    CHECK(t.stars.u8(1, kMark + 1) == 0);
    REQUIRE(run_only(t, rules, kStepAbsorbPass).ok);
    CHECK(t.colonies.u8(1, 0) == 0);
    CHECK(t.stars.u8(1, kMark + 1) == kNone8);
}

TEST_CASE("turn links: an abandoned colony without buildings is destroyed, with the news", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    constexpr int kPops = 0x0A, kLostKind = 7;
    TurnState t = two_empires();
    t.colonies.w8(1, kPops, 0);
    REQUIRE(run_only(t, rules, kStepTurnColonyStep).ok);
    CHECK(t.colonies.u8(1, 0) == kNone8);
    CHECK(t.colonies.u16(1, 2) == kNone16);
    CHECK(t.planets.u16(1, 0) == kNone16);
    CHECK(t.stars.u8(1, 0x38) == 0);  // nobody has a colony at the star
    CHECK(t.colonies.u8(0, 0) == 0);  // the other colony stays
    bool told = false;
    for (const TurnEffect& e : t.effects) {
        told = told || (e.source == "message" && e.v.size() > 1 && e.v[0] == 1 && e.v[1] == kLostKind);
    }
    CHECK(told);
}

TEST_CASE("turn links: a roaming monster that went away by itself ends its event", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    constexpr int kSlot = 19, kMonster = 10, kRoaming = 0x14, kRunning = 2, kNews = 4, kStayOver = 20;
    TurnState t = two_empires();
    t.events.w8(kSlot, 1, kRunning);
    t.num_ships = 1;
    t.ships.w8(0, 0x63, kMonster);
    t.ships.w8(0, 0x64, 0);
    t.ships.w16(0, 0x65, 1);
    t.ships.w16(0, 0x67, 400);
    t.ships.w16(0, 0x69, 200);
    t.ships.w8(0, kRoaming, 1);
    t.colonies.w8(0, 0, 0);
    t.colonies.w8(1, 0, 1);  // empire 1 lives at star 0; nobody is at the monster's star
    t.colonies.w16(1, 2, kNone16);
    t.planets.w16(1, 0, kNone16);
    t.stars.w8(0, 0x38, 3);
    t.stars.w8(1, 0x38, 0);
    TurnHooks hooks;
    for (int s = 1; s <= kTurnStepCount; ++s) {
        if (s != kStepTurnBattleSearch) {
            hooks.replace[static_cast<std::size_t>(s)] = [](TurnState&) {};
        }
    }
    REQUIRE(run_turn(t, rules, hooks).ok);
    CHECK(t.events.u8(kSlot, 1) == kNews);
    CHECK(t.events.u8(kSlot, 2) == kStayOver);
    CHECK(t.ships.u8(0, 0x64) >= 5);
}

TEST_CASE("turn links: people above the limit leave when a deficit sells the building that housed them",
          "[sim][turn]") {
    const TurnRules rules = classic_rules();
    constexpr int kPops = 0x0A, kBuildings = 0x136, kHousing = 15, kMany = 40, kPopRecords = 0x0C;
    TurnState t = two_empires();
    t.players.w32(1, kTreasury, 0xFFFFF000U);  // far in debt
    t.colonies.w8(1, kBuildings + kHousing, 1);
    t.colonies.w8(1, kPops, kMany);
    for (int k = 0; k < kMany; ++k) {
        t.colonies.w32(1, kPopRecords + 4 * k, 0x10);
    }
    REQUIRE(run_only(t, rules, kStepTurnPlayerEconomyStep).ok);
    CHECK(t.colonies.u8(1, kBuildings + kHousing) == 0);
    CHECK(t.colonies.u8(1, kPops) < kMany);
}

TEST_CASE("turn links: an empire without a colony leaves the game after the battles, with the news (#172)",
          "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = two_empires();
    constexpr int kFallenSlot = 29;
    t.colonies.w8(1, 0, 0);  // empire 0 took the last colony
    t.players.w8(1, 0x204, 0);
    t.players.w32(1, kTreasury, 40);
    REQUIRE(run_only(t, rules, kStepTurnBattleSearch).ok);
    CHECK(t.players.u8(0, kElim) == 0);
    CHECK(t.players.u8(1, kElim) == 1);
    CHECK(t.players.u32(1, kTreasury) == 0);
    CHECK(t.events.u8(kFallenSlot, 0) == 1);
    CHECK(t.events.u8(kFallenSlot, 1) == 1);
}

TEST_CASE("turn links: a technology a spy steals belongs to his empire at once (#172)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    constexpr int kTechs = 80;
    bool stolen = false;
    for (std::uint32_t seed = 1; seed < 60 && !stolen; ++seed) {
        TurnState t = two_empires();
        t.rng.set_seed(seed * 7919U);
        t.difficulty = 2;
        for (int p = 0; p < 2; ++p) {
            t.players.w8(p, kContact + 1 - p, 1);
        }
        t.players.w8(1, kSpies + 0, 40);  // 40 spies of empire 1 at empire 0, on espionage
        for (int k = 1; k < kTechs; ++k) {
            t.players.w8(0, kTech + k, 3);
            t.players.w8(1, kTech + k, 1);
        }
        REQUIRE(run_only(t, rules, kStepSpyTurn).ok);
        int known = 0;
        for (int k = 1; k < kTechs; ++k) {
            known += t.players.u8(1, kTech + k) == 3 ? 1 : 0;
        }
        stolen = known > 0;
    }
    CHECK(stolen);
}

// The original designs a computer's five warships inside the gain, before the gain's own draw that reveals a hidden
// application (turn 95 of a recorded game: every compared byte equal only in this order).
TEST_CASE("turn links: a technology captured with a colony draws the ship designs before the reveal (#410)",
          "[sim][turn][battles]") {
    const TurnRules rules = classic_rules();
    constexpr int kWar = 0x627, kRandomResearch = 0x8B4, kTransports = 6, kTechs = 80;
    int revealed = 0;
    int looked = 0;
    for (std::uint32_t seed = 1; seed < 40; ++seed) {
        CAPTURE(seed);
        TurnState t = two_empires();
        t.rng.set_seed(seed * 7919U);
        t.difficulty = 2;
        t.players.w8(0, kController, 0);
        t.players.w8(0, kWar + 1, 5);
        t.players.w8(1, kWar + 0, 5);
        t.players.w8(1, kRandomResearch, 1);
        for (int k = 1; k < kTechs; ++k) {
            t.players.w8(0, kTech + k, 3);
        }
        // Empire 1: a warship and transports with troops at the undefended colony of empire 0.
        t.num_ships = 1 + kTransports;
        for (int i = 0; i < t.num_ships; ++i) {
            t.ships.w8(i, 0x11, i == 0 ? 0 : 2);
            t.ships.w8(i, 0x63, 1);
            t.ships.w8(i, 0x64, 0);
            t.ships.w16(i, 0x65, 0);
        }
        t.ships.w8(0, 0x10, 4);  // a large hull with drive, computer and armour
        t.ships.w8(0, 0x13, 1);
        t.ships.w8(0, 0x15, 1);
        t.ships.w8(0, 0x16, 1);
        t.ships.w16(0, 0x1C, 4);  // two pieces of a beam weapon: too little to destroy the colony
        t.ships.w8(0, 0x1E, 2);
        t.ships.w8(0, 0x1F, 2);
        t.ships.w8(0, 0x20, 0x10);
        t.colonies.w8(0, 0x0A, 4);  // four colonists
        for (int k = 0; k < 4; ++k) {
            t.colonies.w32(0, 0x0C + 4 * k, 0);
        }
        // The search asks a human for the target; the hook names the colony and leaves the fight to the computer.
        t.players.w8(1, kController, kHuman);
        TurnHooks hooks;
        for (int k = 1; k <= kTurnStepCount; ++k) {
            if (k != kStepTurnBattleSearch) {
                hooks.replace[static_cast<std::size_t>(k)] = [](TurnState&) {};
            }
        }
        hooks.battle_target = [](TurnState&, EconomyState& st, int, int empire) {
            st.players.w8(empire, kController, 0);
            return std::pair<int, int>{-1, 0};
        };
        REQUIRE(run_turn(t, rules, hooks).ok);
        if (t.colonies.u8(0, 0) != 1) {
            continue;  // the colony holds
        }
        for (int k = 1; k < 204; ++k) {
            revealed += t.players.u8(1, kTech + k) == 1 ? 1 : 0;
        }
        // rnd(1000) allows a capture, rnd(weights) picks it, then the first design rolls rnd(20).
        for (std::size_t i = 0; i + 2 < t.draws.size(); ++i) {
            if (t.draws[i].n == 1000 && t.draws[i + 1].n > 20 && t.draws[i + 1].n < kTechs) {
                ++looked;
                CHECK(t.draws[i + 2].n == 20);
            }
        }
    }
    CHECK(revealed > 0);
    CHECK(looked > 0);  // else the order was not tested
}

namespace {

constexpr int kPopulation = 0xA6, kAttitude = 0x617, kTreaty = 0x627;

// `n` empires that know each other at turn 30: a council meets. Empire 0 is the human; no colonies but the two.
TurnState council_game(int n) {
    TurnState t = two_empires();
    t.num_players = n;
    t.stardate = 35030;
    for (int a = 0; a < n; ++a) {
        t.players.w16(a, kPopulation, a == 1 ? 300 : a == 2 ? 60 : 10);
        for (int b = 0; b < n; ++b) {
            t.players.w8(a, kContact + b, a != b ? 1 : 0);
        }
    }
    return t;
}

// The human's vote and answer at the council of the turn.
TurnHooks human_votes(CouncilPlan plan) {
    TurnHooks hooks;
    hooks.council_vote = [plan](const CouncilState&, const CouncilRules&) { return plan; };
    return hooks;
}

}  // namespace

TEST_CASE("turn links: every vote of a council changes what the candidates think of the voter",
          "[sim][turn][council]") {
    const TurnRules rules = classic_rules();
    TurnState t = council_game(3);
    t.players.w16(1, kPopulation, 60);  // nobody reaches two thirds
    REQUIRE(run_only(t, rules, kStepCouncilTrigger, human_votes(kCouncilNobody)).ok);
    CHECK(t.council.session == council_in_session);
    // Both candidates voted for themselves: each likes the other less. The human abstained: both like him less.
    for (const auto& [voter, candidate] : {std::array{1, 2}, std::array{2, 1}, std::array{0, 1}, std::array{0, 2}}) {
        INFO("voter " << voter << " candidate " << candidate);
        CHECK(t.players.i8(candidate, kAttitude + voter) < 0);
        CHECK(t.players.i8(candidate, kAttitude + voter) == t.players.i8(voter, kAttitude + candidate));
    }
}

TEST_CASE("turn links: a refused ruling hands the other empires over and starts the war", "[sim][turn][council]") {
    const TurnRules rules = classic_rules();
    for (const int answer : {0, 1}) {
        INFO("answer " << answer);
        TurnState t = council_game(4);
        REQUIRE(run_only(t, rules, kStepCouncilTrigger, human_votes({.vote = 2, .answer = answer})).ok);
        CHECK(t.council.session == council_other_elected);
        CHECK(t.diplomacy.mode == council_other_elected);  // the total war of the later turns
        CHECK(t.council.winner == (answer == 0 ? 1 : -1));
        CHECK((t.players.u8(0, kTreaty + 1) >= 4) == (answer == 1));
        CHECK(t.players.u8(1, kTreaty + 0) == t.players.u8(0, kTreaty + 1));
        for (const int p : {2, 3}) {
            CHECK(t.players.u8(p, kElim) == answer);
            CHECK(t.players.u8(p, kMaster) == kNone8);
        }
    }
}

TEST_CASE("turn links: an event goes with a colony that a refused ruling hands over (#2587)",
          "[sim][turn][council][fixes]") {
    constexpr int kSlotState = 1, kSlotTarget = 3;
    const TurnRules original = classic_rules();
    TurnRules repaired = original;
    repaired.events.fix_new_owner = true;
    for (const int kind : {2, 16, 17}) {  // a comet, a plague, a boom
        for (const int answer : {0, 1}) {
            CAPTURE(kind, answer);
            const auto after = [&](const TurnRules& rules) {
                TurnState t = council_game(4);
                t.colonies.w8(0, 0, 2);  // the colony with the event is empire 2's
                t.stars.w8(0, 0x38, 4);
                t.events.w8(kind, 0, 2);
                t.events.w8(kind, kSlotState, ev_run_news);
                t.events.w16(kind, kSlotTarget, 0);
                REQUIRE(run_only(t, rules, kStepCouncilTrigger, human_votes({.vote = 2, .answer = answer})).ok);
                return std::array<std::int64_t, 3>{t.colonies.u8(0, 0), t.events.u8(kind, 0), t.rng.seed()};
            };
            const auto before = after(original);
            const auto now = after(repaired);
            CHECK(before[0] == (answer == 1 ? 1 : 2));  // the elected empire takes it when the ruling is refused
            CHECK(before[1] == 2);
            CHECK(now[0] == before[0]);
            CHECK(now[1] == now[0]);
            CHECK(now[2] == before[2]);
        }
    }
}

TEST_CASE("turn links: a council left without an answer keeps the election and the game, as in the original (#2310)",
          "[sim][turn][council][classic]") {
    const TurnRules rules = classic_rules();
    constexpr int kTotalWar = 6, kAlliance = 2, kWorstAttitude = -100;
    constexpr int kNoAnswer = 2;
    for (const bool human_elected : {false, true}) {
        CAPTURE(human_elected);
        TurnState t = council_game(4);
        if (human_elected) {
            t.players.w16(0, kPopulation, 300);
            t.players.w16(1, kPopulation, 60);
        }
        for (const auto& [a, b] : {std::array{0, 1}, std::array{1, 0}, std::array{2, 3}, std::array{3, 2}}) {
            t.players.w8(a, kTreaty + b, kAlliance);
        }
        REQUIRE(run_only(t, rules, kStepCouncilTrigger, human_votes({.vote = 0, .answer = kNoAnswer})).ok);
        // The election is noted, but nobody has won, joined the ruler or lost a treaty.
        const int session = human_elected ? council_human_elected : council_other_elected;
        CHECK(t.council.session == session);
        CHECK(t.diplomacy.mode == session);
        CHECK(t.council.winner == -1);
        CHECK(t.council.next_turn == 30 + 25);
        for (int p = 0; p < 4; ++p) {
            CHECK(t.players.u8(p, kElim) == 0);
            CHECK(t.players.u8(p, kMaster) == kNone8);
        }
        CHECK(t.players.u8(0, kTreaty + 1) == kAlliance);
        CHECK(t.players.u8(2, kTreaty + 3) == kAlliance);
        // The next turn: total war between all when somebody else was elected, nothing when it was the human.
        t.stardate += 1;
        REQUIRE(run_only(t, rules, kStepDiplomacyAttitudeDrift).ok);
        for (int a = 0; a < 4; ++a) {
            for (int b = 0; b < 4; ++b) {
                if (a != b) {
                    CAPTURE(a, b);
                    CHECK((t.players.u8(a, kTreaty + b) == kTotalWar) == !human_elected);
                    CHECK((t.players.i8(a, kAttitude + b) == kWorstAttitude) == !human_elected);
                }
            }
        }
        // Nothing is asked again before the next meeting is due; that one starts anew and ends the total war's rule.
        int asked = 0;
        TurnHooks hooks;
        hooks.council_vote = [&asked](const CouncilState& meeting, const CouncilRules&) {
            ++asked;
            CHECK(meeting.session == council_in_session);
            return CouncilPlan{.vote = 2, .answer = kNoAnswer};
        };
        t.stardate = 35030 + 24;
        REQUIRE(run_only(t, rules, kStepCouncilTrigger, hooks).ok);
        CHECK(asked == 0);
        CHECK(t.council.session == session);
        t.stardate = 35030 + 25;
        for (int p = 0; p < 4; ++p) {
            t.players.w16(p, kPopulation, 60);  // nobody reaches two thirds
        }
        REQUIRE(run_only(t, rules, kStepCouncilTrigger, hooks).ok);
        CHECK(asked == 1);
    }
}

TEST_CASE("turn links: a treaty the campaign keeps survives the turns after a refused ruling (#2308)",
          "[sim][turn][council][campaign]") {
    const TurnRules rules = classic_rules();
    TurnState t = council_game(4);
    for (const auto& [a, b] : {std::array{0, 1}, std::array{1, 0}}) {
        t.players.w8(a, kTreaty + b, 2);  // an alliance
    }
    lock_treaty(t.players, 0, 1, 35030 + 20);
    REQUIRE(run_only(t, rules, kStepCouncilTrigger, human_votes({.vote = 2, .answer = 1})).ok);
    REQUIRE(t.diplomacy.mode == council_other_elected);
    CHECK(t.players.u8(0, kTreaty + 1) == 2);  // no war in the turn of the refusal
    for (int turn = 0; turn < 2; ++turn) {
        CAPTURE(turn);
        REQUIRE(run_only(t, rules, kStepDiplomacyAttitudeDrift).ok);
        CHECK(t.players.u8(0, kTreaty + 1) == 2);
        CHECK(t.players.u8(1, kTreaty + 0) == 2);
    }
}

// Only an actual refusal owes a war. The council also remembers an election nobody answered.
TEST_CASE("turn links: refusing one's own election delays war until the treaty unlocks (#2326)",
          "[sim][turn][council][campaign]") {
    const TurnRules rules = classic_rules();
    for (const int answer : {1, 2}) {
        CAPTURE(answer);
        TurnState t = council_game(4);
        t.players.w16(0, kPopulation, 300);
        t.players.w16(1, kPopulation, 61);
        t.players.w8(0, kTreaty + 1, 2);
        t.players.w8(1, kTreaty, 2);
        constexpr int kTrade = dip::kTrade, kResearch = dip::kResearch, kTribute = dip::kTribute;
        const auto pacts = [&t] {
            return std::array{t.players.u8(0, kTrade + 1), t.players.u8(1, kTrade), t.players.u8(0, kResearch + 1),
                              t.players.u8(1, kResearch), t.players.u8(1, kTribute)};
        };
        for (const int pact : {kTrade, kResearch}) {
            t.players.w8(0, pact + 1, 1);
            t.players.w8(1, pact, 1);
        }
        t.players.w8(1, kTribute, 1);  // the candidate pays the person
        const auto agreed = pacts();
        lock_treaty(t.players, 0, 1, 35032);
        REQUIRE(run_only(t, rules, kStepCouncilTrigger, human_votes({.vote = 0, .answer = answer})).ok);
        REQUIRE(t.council.session == council_human_elected);
        CHECK(t.players.mark(kCouncilWars + 1) == (answer == 1 ? 1U : 0U));
        CHECK(t.players.u8(0, kTreaty + 1) == 2);
        CHECK(pacts() == agreed);
        REQUIRE(t.stardate == 35031);  // run_only advances the date, too
        REQUIRE(run_only(t, rules, kStepDiplomacyAttitudeDrift).ok);
        CHECK(t.players.u8(0, kTreaty + 1) == 2);
        CHECK(pacts() == agreed);
        REQUIRE(t.stardate == 35032);
        REQUIRE(run_only(t, rules, kStepDiplomacyAttitudeDrift).ok);
        CHECK((t.players.u8(0, kTreaty + 1) >= 4) == (answer == 1));
        CHECK(t.players.u8(1, kTreaty) == t.players.u8(0, kTreaty + 1));
        CHECK(t.players.mark(kCouncilWars + 1) == 0);
        CHECK(pacts() == (answer == 1 ? decltype(agreed){} : agreed));  // all of it ends with the war
        // The person is told why, once, and nobody else.
        const auto told = [&t] {
            std::vector<std::pair<int, int>> out;
            for (const TurnEffect& e : t.effects) {
                const auto m = message_of(e);
                if (m && m->second.kind == static_cast<int>(MessageKind::election_war)) {
                    out.emplace_back(m->first, m->second.u8(2));
                }
            }
            return out;
        };
        CHECK(told() == (answer == 1 ? std::vector<std::pair<int, int>>{{0, 1}} : std::vector<std::pair<int, int>>{}));
        // Peace made later is not undone by the same refusal.
        t.players.w8(0, kTreaty + 1, 0);
        t.players.w8(1, kTreaty, 0);
        t.effects.clear();
        REQUIRE(run_only(t, rules, kStepDiplomacyAttitudeDrift).ok);
        CHECK(t.players.u8(0, kTreaty + 1) == 0);
        CHECK(told().empty());
    }
}

TEST_CASE("turn links: after a refused ruling nothing counts that was asked before the meeting (#1715)",
          "[sim][turn][council][fixes]") {
    constexpr int kMessage = 0x657, kPeace = 0x53, kTrade = 0x63, kNews = 0x5F;
    for (const bool repaired : {false, true}) {
        TurnRules rules = classic_rules();
        rules.diplomacy.fix_outdated_requests = repaired;
        for (const int answer : {0, 1}) {
            INFO("repaired " << repaired << ", answer " << answer);
            TurnState t = council_game(4);
            t.players.w8(1, kMessage + 0, answer == 1 ? kTrade : kPeace);  // the elected empire
            t.players.w8(1, kTreaty + 0, answer == 1 ? 0 : 5);
            t.players.w8(0, kTreaty + 1, answer == 1 ? 0 : 5);
            t.players.w8(2, kMessage + 0, kNews);  // no request: it stays
            REQUIRE(run_only(t, rules, kStepCouncilTrigger, human_votes({.vote = 2, .answer = answer})).ok);
            CHECK((t.players.u8(1, kMessage + 0) == 0) == (repaired && answer == 1));
            CHECK(t.players.u8(2, kMessage + 0) == kNews);
        }
    }
}

TEST_CASE("turn links: a refused ruling leaves a star that was given up in a battle of the same turn alone",
          "[sim][turn][council]") {
    const TurnRules rules = classic_rules();
    constexpr int kMark = 0x67, kOffered = 8;
    TurnState t = council_game(4);
    t.stars.w8(1, kMark + 1, kOffered + 3);  // step 25 of this turn: empire 1 offers its star to empire 3
    REQUIRE(run_only(t, rules, kStepCouncilTrigger, human_votes({.vote = 2, .answer = 1})).ok);
    CHECK(t.colonies.u8(1, 0) == 1);                  // not to an empire 11 that does not exist
    CHECK(t.stars.u8(1, kMark + 1) == kOffered + 3);  // step 5 of the next turn decides
}

TEST_CASE("turn links: the council knows who holds the planet at the first star", "[sim][turn][council]") {
    const TurnRules rules = classic_rules();
    constexpr int kPlanetKind = 4, kPlanet = 3, kGasGiant = 2;
    for (const auto& [kind, owner] : {std::array{kPlanet, 1}, std::array{kGasGiant, kNone8}}) {
        TurnState t = council_game(3);
        t.planets.w8(0, kPlanetKind, kind);
        t.colonies.w8(0, 0, 1);
        int seen = -2;
        TurnHooks hooks;
        hooks.council_vote = [&seen](const CouncilState& meeting, const CouncilRules&) {
            seen = meeting.orion_owner;
            return kCouncilNobody;
        };
        REQUIRE(run_only(t, rules, kStepCouncilTrigger, hooks).ok);
        CHECK(seen == owner);
    }
}

TEST_CASE("turn links: the human sees the votes the turn counts, also after a battle (#481)", "[sim][turn][council]") {
    const TurnRules rules = classic_rules();
    std::set<std::vector<int>> meetings;  // the AIs' votes that came up
    for (int battle = 0; battle < 24; ++battle) {
        for (int vote = 0; vote < 3; ++vote) {
            INFO("draws of the battle " << battle << " vote " << vote);
            TurnState t = council_game(6);
            for (int p = 0; p < 6; ++p) {
                t.players.w16(p, kPopulation, 60 - p);  // close, so the random votes decide
            }
            TurnHooks hooks;
            hooks.replace[kStepTurnBattleSearch] = [battle](TurnState& ts) {  // what a battle does to the votes
                for (int k = 0; k < battle; ++k) {
                    static_cast<void>(ts.rng.rnd(100));
                }
            };
            CouncilOutcome shown;
            int asked = 0;
            std::size_t draws = 0;
            hooks.council_vote = [&](const CouncilState& meeting, const CouncilRules& council) {
                ++asked;
                draws = t.draws.size();
                shown = council_outcome(meeting, council, vote);
                Rng copy = meeting.rng;
                static_cast<void>(copy.rnd(2));
                CHECK(t.draws.size() == draws);  // looking at the outcome draws nothing in the turn
                meetings.insert({meeting.tally[0], meeting.tally[1]});
                return CouncilPlan{.vote = vote, .answer = 1};
            };
            REQUIRE(run_only(t, rules, kStepCouncilTrigger, hooks).ok);
            CHECK(asked == 1);
            CHECK(draws >= static_cast<std::size_t>(battle));
            CHECK(t.council.tally == shown.tally);
            CHECK(t.council.session == (shown.winner < 0   ? council_in_session
                                        : shown.human_wins ? council_human_elected
                                                           : council_other_elected));
        }
    }
    CHECK(meetings.size() > 1);  // the battle really changes the votes
}

TEST_CASE("turn links: no council with several humans, none counted without a voter (#481)", "[sim][turn][council]") {
    const TurnRules rules = classic_rules();
    int asked = 0;
    TurnHooks hooks;
    hooks.council_vote = [&asked](const CouncilState&, const CouncilRules&) {
        ++asked;
        return kCouncilNobody;
    };
    TurnState seats = council_game(3);
    seats.game_mode = kHotseatMode;
    REQUIRE(run_only(seats, rules, kStepCouncilTrigger, hooks).ok);
    CHECK(asked == 0);
    CHECK(seats.council.session == council_none);
    TurnState alone = council_game(3);
    REQUIRE(run_only(alone, rules, kStepCouncilTrigger).ok);
    CHECK(alone.council.session == council_none);
    CHECK_FALSE(alone.notes.empty());
}

TEST_CASE("turn links: technologies found at a star change the colonies' output at once", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = two_empires();
    constexpr int kSpecial = 0x28, kArtifacts = 10, kFieldState = 0xC4, kGross = 0xED, kStale = 999;
    t.stars.w8(1, kSpecial, kArtifacts);
    for (int f = 0; f < 83; ++f) {
        t.players.w8(1, kFieldState + f, 2);
    }
    t.num_ships = 1;
    t.ships.w8(0, 0x63, 1);
    t.ships.w8(0, 0x64, 0);
    t.ships.w16(0, 0x65, 1);
    t.colonies.w16(1, kGross, kStale);
    REQUIRE(run_only(t, rules, kStepTurnBattleSearch).ok);
    int known = 0;
    for (int a = 1; a < 204; ++a) {
        known += t.players.u8(1, kTech + a) == 3 ? 1 : 0;
    }
    CHECK(known > 0);
    CHECK(t.colonies.u16(1, kGross) != kStale);
}

TEST_CASE("turn links: a completed field changes the colonies and the starting designs in the same step",
          "[sim][turn]") {
    const TurnRules rules = classic_rules();
    constexpr int kFieldState = 0xC4, kField = 0x321, kPoints = 0x1EB, kGross = 0xED, kStale = 999, kDesigns = 0x326;
    constexpr int kFirstDrive = 0x16, kOrdinary = 1;
    for (const int field : {kFirstDrive, kOrdinary}) {
        for (const bool complete : {true, false}) {
            CAPTURE(field, complete);
            TurnState t = two_empires();
            t.players.w8(1, kController, kHuman);
            t.scout_name = "scout";
            t.hull_names = {"a", "b", "c", "d", "e", "f"};
            t.players.w8(1, kFieldState + field, 2);
            for (int a = 1; a < 204; ++a) {
                t.players.w8(1, kTech + a, 1);
            }
            t.players.w8(1, kField, field);
            t.players.w8(1, 0x322, static_cast<int>(rules.research.field_apps[static_cast<std::size_t>(field)][0]));
            t.players.w32(1, kPoints, complete ? 1000000 : 0);
            t.colonies.w16(1, kGross, kStale);
            REQUIRE(run_only(t, rules, kStepTurnPlayerEconomyStep).ok);
            CHECK((t.colonies.u16(1, kGross) == kStale) != complete);
            // Only a starting field writes a human's designs anew: the first one is the scout again.
            CHECK((t.players.u8(1, kDesigns) == 's') == (complete && field == kFirstDrive));
        }
    }
}

TEST_CASE("turn links: the recall pass marks the stars with their owners anew", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = two_empires();
    constexpr int kOwnerMark = 0x14;
    t.players.w8(0, kContact + 1, 1);
    t.stars.w8(0, kOwnerMark, kNone8);
    t.stars.w8(0, 0x33, 0xFF);
    REQUIRE(run_only(t, rules, kStepSupplyRecallPass).ok);
    CHECK(t.stars.u8(0, kOwnerMark) == 0);
}

TEST_CASE("turn links: the first ship at the star of the special 11 makes news", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    constexpr int kSpecial = 0x28, kVisited = 0x33, kNews = 32;
    for (const int visited : {0, 1}) {
        CAPTURE(visited);
        TurnState t = two_empires();
        t.stars.w8(1, kSpecial, 11);
        t.stars.w8(1, kVisited, visited);
        t.num_ships = 1;
        t.ships.w8(0, 0x63, 1);
        t.ships.w8(0, 0x64, 1);
        t.ships.w16(0, 0x65, 501);
        t.ships.w16(0, 0x67, 400);
        t.ships.w16(0, 0x69, 200);
        t.ships.w8(0, 0x6C, 1);
        t.ships.w8(0, 0x6D, 1);
        REQUIRE(run_only(t, rules, kStepFleetMovementPass).ok);
        REQUIRE(t.ships.u8(0, 0x64) == 0);
        CHECK(t.events.u8(kNews, 1) == (visited != 0 ? 0 : 1));
        CHECK(t.events.u8(kNews, 0) == (visited != 0 ? 0 : 1));
    }
}
