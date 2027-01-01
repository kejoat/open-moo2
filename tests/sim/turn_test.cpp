// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the turn loop (issue #141) on synthetic states: the step table, the order of the 51 steps, hooks, the draw
// log and the stardate. No game data; the parity with the original's recorded turns is in turn_parity_test.cpp.
#include "openmoo2/sim/turn.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "economy_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/map_counts.hpp"
#include "openmoo2/sim/rule_fixes.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic turn rules from data/rules.
TurnRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// A galaxy without empires: every port loops over nothing, so the built-in steps run on empty tables.
TurnState empty_state() {
    TurnState t;
    t.rng.set_seed(0x12345678U);
    t.stardate = 35010;
    for (int p = 0; p < kPlayerSlotCount; ++p) {
        t.players.w8(p, 0xE72, 0xFF);  // no empire has a master (a zeroed table would read "master = empire 0")
    }
    return t;
}

}  // namespace

TEST_CASE("turn: the step table has the 51 calls in the order of the original", "[sim][turn]") {
    const auto& steps = turn_steps();
    REQUIRE(steps.size() == 51);
    std::set<std::string> labels;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        CHECK(steps[i].number == static_cast<int>(i) + 1);
        labels.insert(steps[i].label);
    }
    CHECK(labels.size() == 50);  // the colony pass runs twice (30 and 34)
    CHECK(std::string(steps[kStepSpyTurn - 1].label) == "spy_turn");
    CHECK(std::string(steps[kStepLeaderOfferRoll - 1].label) == "leader_offer_roll");
    CHECK(steps[kStepFleetMovementPass - 1].kind == StepKind::ported);
    CHECK(steps[kStepMouseFieldTableSet - 1].kind == StepKind::ui_only);
}

TEST_CASE("turn: an empty galaxy runs every step once and moves the stardate", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    const TurnReport rep = run_turn(t, rules);
    REQUIRE(rep.ok);
    REQUIRE(rep.runs.size() == 51);
    for (const auto& run : rep.runs) {
        CHECK(run.ran == (run.step != kStepInvaderTurn));  // option off; the council test passes in mode 0
        CHECK_FALSE(run.hooked);
    }
    CHECK(t.stardate == 35011);
    // The event gate draws once (a quiet turn), nothing else draws without empires.
    CHECK(rep.runs[kStepDetermineEvent - 1].draws == 1);
    CHECK(t.draws.size() == 1);
}

TEST_CASE("turn: hooks replace steps, run in order and their draws are logged per step", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    std::vector<int> order;
    TurnHooks hooks;
    hooks.before_step = [&order](TurnState&, int step) { order.push_back(step); };
    hooks.replace[kStepAiEmpireNeeds] = [](TurnState& s) {
        (void)s.rng.rnd(9);
        (void)s.rng.rnd(100);
    };
    hooks.replace[kStepFleetMovementPass] = [](TurnState& s) { (void)s.rng.rnd(3); };
    const TurnReport rep = run_turn(t, rules, hooks);
    REQUIRE(rep.ok);
    CHECK(rep.runs[kStepAiEmpireNeeds - 1].hooked);
    CHECK(rep.runs[kStepAiEmpireNeeds - 1].draws == 2);
    CHECK(rep.runs[kStepFleetMovementPass - 1].draws == 1);
    CHECK(rep.runs[kStepAiEmpireNeeds - 1].first_draw == 0);
    CHECK(rep.runs[kStepFleetMovementPass - 1].first_draw == 2);
    CHECK(t.draws.size() == 4);
    CHECK(t.draws[0].n == 9);
    CHECK(t.draws[1].n == 100);
    CHECK(t.draws[2].n == 3);
    CHECK(t.draws[3].n == 512);
    REQUIRE(order.size() == 50);  // all steps but the race 13 routine
    CHECK(order.front() == 1);
    CHECK(std::is_sorted(order.begin(), order.end()));
    // The log's last state is the generator's state.
    CHECK(t.draws.back().state == t.rng.seed());
}

TEST_CASE("turn: the map after the turn shows the stars of an empire met in this turn (#269)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    for (const bool met : {false, true}) {
        TurnState t = empty_state();
        TurnHooks hooks;
        hooks.before_step = [met](TurnState& s, int step) {
            if (step != 51) {
                return;  // the steps that look at empires and colonies are over
            }
            s.num_players = 2;
            s.num_stars = s.num_planets = s.num_colonies = 1;
            s.players.w8(0, 0x584 + 1, met ? 1 : 0);
            s.planets.w16(0, 0, 0);
            s.colonies.w8(0, 0, 1);
            s.stars.w16(0, 0x4A, 0);
            for (int orbit = 1; orbit < 5; ++orbit) {
                s.stars.w16(0, 0x4A + 2 * orbit, 0xFFFF);
            }
        };
        REQUIRE(run_turn(t, rules, hooks).ok);
        CHECK(t.stars.i8(0, 0x14) == (met ? 1 : -1));
    }
}

TEST_CASE("turn: the same start gives the same draws, and logging does not change the stream", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState a = empty_state();
    TurnState b = empty_state();
    TurnHooks hooks;
    hooks.replace[kStepAiColonyPlannerPass] = [](TurnState& s) { (void)s.rng.rnd(700); };
    REQUIRE(run_turn(a, rules, hooks).ok);
    REQUIRE(run_turn(b, rules, hooks).ok);
    CHECK(a.draws == b.draws);
    Rng plain{0x12345678U};
    (void)plain.rnd(700);
    (void)plain.rnd(512);
    CHECK(plain.seed() == a.rng.seed());
}

TEST_CASE("turn: log lines for everything change neither the draws nor the state", "[sim][turn][log]") {
    const TurnRules rules = classic_rules();
    TurnState quiet = empty_state();
    REQUIRE(run_turn(quiet, rules).ok);

    log::Config config;
    config.levels = "sim=trace";
    config.read_env = false;
    config.console = false;
    REQUIRE(log::init(config));
    TurnState logged = empty_state();
    const bool ok = run_turn(logged, rules).ok;
    const std::size_t lines = log::recent_lines().size();
    log::shutdown();
    REQUIRE(ok);
    CHECK(lines > 51);  // at least one line per step
    CHECK(logged.draws == quiet.draws);
    CHECK(logged.rng.seed() == quiet.rng.seed());
    CHECK(logged.stardate == quiet.stardate);
    CHECK(std::ranges::equal(logged.players.bytes(), quiet.players.bytes()));
}

TEST_CASE("turn: the invader routine step runs only with the option on", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    t.options.invader_attacks = 1;
    int calls = 0;
    TurnHooks hooks;
    hooks.replace[kStepInvaderTurn] = [&calls](TurnState&) { ++calls; };
    const TurnReport rep = run_turn(t, rules, hooks);
    REQUIRE(rep.ok);
    CHECK(calls == 1);
    CHECK(rep.runs[kStepInvaderTurn - 1].ran);
}

TEST_CASE("turn: the council step is skipped outside game mode 0", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    t.game_mode = 2;
    const TurnReport rep = run_turn(t, rules);
    REQUIRE(rep.ok);
    CHECK_FALSE(rep.runs[kStepCouncilTrigger - 1].ran);
}

TEST_CASE("turn: the ported movement and AI steps run built in, the research rating and strength hooks see their step",
          "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    std::vector<int> rating_steps;
    int strength_calls = 0;
    TurnHooks hooks;
    hooks.ai_ratings = [&rating_steps](TurnState& s) { rating_steps.push_back(s.step); };
    hooks.ai_ship_strengths = [&strength_calls](TurnState&) {
        ++strength_calls;
        return std::vector<std::uint16_t>{};
    };
    const TurnReport rep = run_turn(t, rules, hooks);
    REQUIRE(rep.ok);
    CHECK(rating_steps == std::vector<int>{kStepAiResearchPass});  // the data pass draws its own ratings (#192)
    CHECK(strength_calls == 1);
    for (const int step : {kStepAiComputeData, kStepAiEmpireNeeds, kStepAiColonyPlannerPass, kStepFleetMovementPass,
                           kStepTurnBattleSearch, kStepSupplyRecallPass}) {
        CHECK_FALSE(rep.runs[static_cast<std::size_t>(step - 1)].hooked);
    }
}

TEST_CASE("turn: the research pass (step 16) draws the empire ratings again like the data pass (step 5)",
          "[sim][turn][ai]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    t.num_players = 3;  // empires with the same (no) technology: every pair of the rating table draws
    const TurnReport rep = run_turn(t, rules);
    REQUIRE(rep.ok);
    const auto& data_pass = rep.runs[static_cast<std::size_t>(kStepAiComputeData - 1)];
    const auto& research_pass = rep.runs[static_cast<std::size_t>(kStepAiResearchPass - 1)];
    CHECK(data_pass.draws > 0);
    CHECK(research_pass.draws ==
          data_pass.draws);  // without them every later step of the turn runs on a shifted stream
}

TEST_CASE("turn: the history step advances the turn number, writes the graph values and rescales old entries",
          "[sim][turn][history]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    t.num_players = 1;
    t.players.w16(0, 0xA6, 40);  // population
    t.history_index = 32;
    t.history_scale = {1, 1, 1, 1};
    t.players.w8(0, 0xB9B + 31, 7);  // an older population entry
    record_history(t, rules.economy);
    CHECK(t.history_index == 33);
    CHECK(t.players.u8(0, 0xB9B + 32) == 40);
    CHECK(t.history_scale[0] == 1);

    // A value above 250 per scale raises the scale and rescales the older entries (old * 1 / 2).
    t.players.w16(0, 0xA6, 600);
    record_history(t, rules.economy);
    CHECK(t.history_scale[0] == 3);  // 600 / 2 = 300 > 250, 600 / 3 = 200
    CHECK(t.history_index == 34);
    CHECK(t.players.u8(0, 0xB9B + 33) == 200);
    CHECK(t.players.u8(0, 0xB9B + 32) == 13);  // 40 / 3
    CHECK(t.players.u8(0, 0xB9B + 31) == 2);   // 7 / 3

    // The write position wraps at 350.
    t.history_index = 349;
    record_history(t, rules.economy);
    CHECK(t.history_index == 0);
}

TEST_CASE("turn: a whole turn advances the turn number of the history block", "[sim][turn][history]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    t.history_index = 32;
    REQUIRE(run_turn(t, rules).ok);
    CHECK(t.history_index == 33);
}

namespace {
// The empires of these states have no colony, so the end of step 25 would take them out of the game.
void keep_empires(TurnHooks& hooks) {
    hooks.replace[static_cast<std::size_t>(kStepTurnBattleSearch)] = [](TurnState&) {};
}
}  // namespace

TEST_CASE("turn: the empire flags are cleared at step 18 and set by a negative income at step 31",
          "[sim][turn][history]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    t.num_players = 2;
    t.interesting = {1, 1, 1, 0, 0, 0, 0, 1};
    t.players.w8(0, 0x584, 1);  // every empire knows itself (the contact recalculation of step 41 keeps its row)
    t.players.w8(1, 0x585, 1);
    TurnHooks hooks;
    keep_empires(hooks);
    // The economy recomputes the income of an empire without colonies; the hook runs just before the flag test.
    hooks.after_player_research = [](TurnState& s, int p) {
        if (p == 1) {
            s.players.w16(1, 0xB0, static_cast<std::uint16_t>(-5));
        }
    };
    REQUIRE(run_turn(t, rules, hooks).ok);
    CHECK(t.interesting[0] == 0);
    CHECK(t.interesting[1] == 1);
    CHECK(t.interesting[2] == 0);
    CHECK(t.interesting[7] == 0);
}

// The turn has to tell the spies where the blackout is; the races screen asks by itself
// (tests/save/races_screen_test.cpp).
TEST_CASE("turn: a spy leader at the star of a blackout does not help his spies (#1223)", "[sim][turn][espionage]") {
    constexpr int kLeader = 5, kStar = 3, kBlackout = 25;
    const TurnRules rules = classic_rules();
    const auto attack = [&rules](int dark_star) {
        TurnState t = empty_state();
        t.num_players = 2;
        t.players.w8(0, 0x584, 1);
        t.players.w8(1, 0x585, 1);
        t.leaders.w8(kLeader, 0x23, 1);     // a colony leader of empire 0
        t.leaders.w8(kLeader, 0x27, 0x40);  // the plain spy skill: 2 at the first level
        t.leaders.w8(kLeader, 0x39, 1);     // at his post
        t.leaders.w16(kLeader, 0x35, kStar);
        TurnHooks hooks;
        keep_empires(hooks);
        // The event runs just before the spies act, whatever the steps before made of it.
        hooks.before_step = [dark_star](TurnState& s, int step) {
            if (step == kStepSpyTurn) {
                s.events.w8(kBlackout, 1, 4);
                s.events.w16(kBlackout, 3, static_cast<std::uint16_t>(dark_star));
            }
        };
        REQUIRE(run_turn(t, rules, hooks).ok);
        return t.espionage.skills[0];
    };
    CHECK(attack(kStar + 1) == 2);
    CHECK(attack(kStar) == 0);
}

TEST_CASE("turn: a technology completed at step 31 updates drive, speed and range of the empires", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    const std::size_t second_drive = 1, first_fuel = 0;
    const int tech = rules.movement.drive_tech[second_drive];
    const int field = rules.research.app_field[static_cast<std::size_t>(tech)];
    TurnState t = empty_state();
    t.num_players = 1;
    t.players.w8(0, 0x28, 100);  // human: no design draws
    t.players.w8(0, 0x584, 1);   // knows itself
    t.players.w8(0, 0x117 + rules.movement.drive_tech[0], 3);
    t.players.w8(0, 0x117 + rules.movement.fuel_tech[first_fuel], 3);
    t.players.w8(0, 0x117 + tech, 1);
    t.players.w8(0, 0xC4 + field, 2);
    t.players.w8(0, 0x321, field);
    t.players.w8(0, 0x322, tech);
    t.players.w32(0, 0x1EB, 100'000);  // far above the cost: the completion is certain
    TurnHooks hooks;
    keep_empires(hooks);
    REQUIRE(run_turn(t, rules, hooks).ok);
    CHECK(t.players.u8(0, 0x117 + tech) == 3);
    CHECK(t.players.u8(0, 0x59F) == 2);
    CHECK(t.players.u8(0, 0x5A0) == rules.movement.drive_parsecs[second_drive]);
    CHECK(t.players.u16(0, 0x324) == rules.movement.fuel_range[first_fuel]);
}

TEST_CASE("turn: the report probe sets the bit of a human empire once nothing is pending (#191)",
          "[sim][turn][reports]") {
    TurnState t = empty_state();
    t.num_players = 2;
    t.players.w8(0, 0x28, 100);  // human
    t.players.w8(1, 0x28, 3);    // AI
    t.players.w8(0, 0x5A1, 0xFF);
    t.players.w8(1, 0x5A1, 0xFF);
    t.stardate = 35000;
    update_reports_done(t);
    CHECK(t.reports_done == 0);  // not at the start of the game
    t.stardate = 35001;
    t.players.w8(0, 0x5A1, 2);  // a leader offer is pending
    update_reports_done(t);
    CHECK(t.reports_done == 0);
    t.players.w8(0, 0x5A1, 0xFF);
    update_reports_done(t);
    CHECK(t.reports_done == 1);  // only the human empire
}

// Two people at one computer: empire 0 pressed TURN last, empire 1 is asked whom to attack. From then on the original
// sees the stars with the eyes of empire 1, and the random events of the same turn choose their star by these marks.
TEST_CASE("turn: the marks of the stars follow the person who was asked in a battle (#974)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    t.game_mode = kHotseatMode;
    t.num_players = 3;
    t.num_stars = 3;
    t.num_planets = 4;
    t.num_colonies = 4;
    t.num_ships = 1;
    t.current_player = 0;
    t.council.current = 0;
    for (int p = 0; p < 3; ++p) {
        t.players.w8(p, 0x28, p < 2 ? 100 : 3);
        t.players.w8(p, 0x584 + p, 1);  // knows itself
        t.players.w16(p, 0x7C7, 0xFFFF);
    }
    t.players.w8(1, 0x584 + 2, 1);  // only empire 1 has met empire 2, and is at war with it
    t.players.w8(2, 0x584 + 1, 1);
    t.players.w8(1, 0x627 + 2, 5);
    t.players.w8(2, 0x627 + 1, 5);
    for (int c = 0; c < kColonySlotCount; ++c) {
        t.colonies.w8(c, 0, 0xFF);
        t.colonies.w16(c, 2, 0xFFFF);
    }
    for (int s = 0; s < 3; ++s) {
        for (int k = 0; k < 5; ++k) {
            t.stars.w16(s, 0x4A + 2 * k, 0xFFFF);
        }
        t.stars.w8(s, 0x14, 0xFF);
    }
    // Empire 2 has a colony at the stars 0 and 1, the two people have theirs at star 2.
    for (const auto& [colony, star, orbit, owner] :
         {std::array{0, 0, 0, 2}, std::array{1, 1, 0, 2}, std::array{2, 2, 0, 0}, std::array{3, 2, 1, 1}}) {
        t.stars.w16(star, 0x4A + 2 * orbit, colony);
        t.planets.w16(colony, 0, colony);  // the planet has the number of its colony
        t.planets.w8(colony, 2, star);
        t.colonies.w8(colony, 0, owner);
        t.colonies.w16(colony, 2, colony);
        t.colonies.w8(colony, 0x0A, 1);
    }
    for (int i = 0; i < kShipSlotCount; ++i) {
        t.ships.w8(i, 0x64, 5);
        t.ships.w16(i, 0x65, 0xFFFF);
        t.ships.w16(i, 0x74, 0xFFFF);
    }
    t.ships.w8(0, 0x63, 1);  // a warship of empire 1 at star 0
    t.ships.w8(0, 0x64, 0);
    t.ships.w16(0, 0x65, 0);
    int asked = -1;
    TurnHooks hooks;
    for (int step = 1; step <= kTurnStepCount; ++step) {
        if (step != kStepTurnBattleSearch) {
            hooks.replace[static_cast<std::size_t>(step)] = [](TurnState&) {};
        }
    }
    hooks.battle_target = [&asked](TurnState&, EconomyState&, int, int human) {
        asked = human;
        return std::pair<int, int>{-1, -1};  // attacks nobody
    };
    REQUIRE(run_turn(t, rules, hooks).ok);
    REQUIRE(asked == 1);
    CHECK(t.current_player == 1);
    CHECK(t.stars.u8(0, 0x14) == 2);  // empire 0 knows no owner there
    CHECK(t.stars.u8(1, 0x14) == 2);
    CHECK(t.stars.u8(2, 0x14) == 1);  // where both have a colony each sees his own colour
    take_seat(t, rules, 0);           // the next person at the computer sees the stars with his own eyes again
    CHECK(t.stars.u8(0, 0x14) == 0xFF);
    CHECK(t.stars.u8(2, 0x14) == 0);
}

// And the leader of the star (#2192): a destroyed colony names him in its message, one that is taken by mind control in
// an effect of its own.
TEST_CASE("turn: the battle step leaves an asteroid field with the rule, and tells whom it concerns (#1499)",
          "[sim][turn]") {
    constexpr int kKind = 4, kWeapon = 0x26, kLeader = 7, kMindPick = 0x8B8;
    enum class Way : std::uint8_t { original, rule, mind_control };
    for (const Way way : {Way::original, Way::rule, Way::mind_control}) {
        const bool rule = way == Way::rule, taken = way == Way::mind_control;
        CAPTURE(rule, taken);
        TurnRules rules = classic_rules();
        apply_rule_fixes(rules, rule ? std::vector<std::string>{"opt.combat.computer_destroys_planets"}
                                     : std::vector<std::string>{});
        TurnState t = empty_state();
        t.num_players = 2;
        t.num_stars = 2;
        t.num_planets = 2;
        t.num_colonies = 2;
        t.num_ships = 1;
        t.options.tactical_combat_off = 1;
        for (int p = 0; p < 2; ++p) {
            t.players.w8(p, 0x28, p == 0 ? 100 : 3);
            t.players.w16(p, 0x7C7, 0xFFFF);
            for (int o = 0; o < 2; ++o) {
                t.players.w8(p, 0x584 + o, 1);
            }
            t.players.w8(p, 0x627 + 1 - p, 5);  // at war
        }
        for (int c = 0; c < kColonySlotCount; ++c) {
            t.colonies.w8(c, 0, 0xFF);
            t.colonies.w16(c, 2, 0xFFFF);
        }
        for (int s = 0; s < 2; ++s) {  // empire s has the one colony of star s
            for (int k = 0; k < 5; ++k) {
                t.stars.w16(s, 0x4A + 2 * k, k == 0 ? s : 0xFFFF);
            }
            for (int o = 0; o < 8; ++o) {
                t.stars.w8(s, 0x42 + o, 0xFF);
                t.stars.w8(s, 0x67 + o, 0xFF);
            }
            t.stars.w8(s, 0x38, s + 1);  // its bit
            t.planets.w16(s, 0, s);
            t.planets.w8(s, 2, s);
            t.planets.w8(s, kKind, 3);
            t.planets.w8(s, 5, 2);
            t.colonies.w8(s, 0, s);
            t.colonies.w16(s, 2, s);
            t.colonies.w8(s, 0x0A, 1);
            t.colonies.w32(s, 0x0C, static_cast<std::uint32_t>(s | s << 4));
            for (int k = 0; k < 7; ++k) {
                t.colonies.w16(s, 0x115 + 2 * k, 0xFFFF);
            }
        }
        for (int i = 0; i < kShipSlotCount; ++i) {
            t.ships.w8(i, 0x64, 5);
            t.ships.w16(i, 0x65, 0xFFFF);
            t.ships.w16(i, 0x74, 0xFFFF);
        }
        t.stars.w8(0, 0x42, kLeader);  // in the service of the person, at the star of his colony
        t.leaders.w8(kLeader, 0x23, 1);
        t.leaders.w8(kLeader, 0x39, 1);  // his place is star 0, his employer empire 0
        t.players.w8(1, kMindPick, taken ? 1 : 0);
        for (int tech = 1; tech < 204; ++tech) {  // the computer empire knows everything, so its ships are strong
            t.players.w8(1, 0x117 + tech, 3);
        }
        t.num_ships = 6;
        for (int i = 0; i < t.num_ships; ++i) {  // warships of it with the weapon, at the person's star
            t.ships.w8(i, 0x10, 3);
            t.ships.w8(i, 0x13, 1);
            t.ships.w8(i, 0x63, 1);
            t.ships.w8(i, 0x64, 0);
            t.ships.w16(i, 0x65, 0);
            for (const auto& [slot, weapon] : {std::pair{0, 10}, std::pair{1, 24}, std::pair{7, kWeapon}}) {
                t.ships.w16(i, 0x1C + 8 * slot, weapon);
                t.ships.w8(i, 0x1E + 8 * slot, weapon == kWeapon ? 1 : 30);
                t.ships.w8(i, 0x1F + 8 * slot, weapon == kWeapon ? 1 : 30);
                t.ships.w8(i, 0x20 + 8 * slot, 0xF);
                t.ships.w8(i, 0x23 + 8 * slot, 1);
            }
        }
        TurnHooks hooks;
        for (int step = 1; step <= kTurnStepCount; ++step) {
            if (step != kStepTurnBattleSearch && step != kStepAiComputeData) {  // the worth of the colonies
                hooks.replace[static_cast<std::size_t>(step)] = [](TurnState&) {};
            }
        }
        std::vector<std::pair<BattleFilm::Kind, int>> films;
        hooks.battle_film = [&films](TurnState&, EconomyState&, const BattleFilm& film) {
            films.emplace_back(film.kind, film.empire);
        };
        const TurnReport report = run_turn(t, rules, hooks);
        REQUIRE(report.ok);
        for (const TurnEffect& e : t.effects) {
            UNSCOPED_INFO(e.source << " " << (e.v.empty() ? -1 : e.v[0]));
        }
        std::vector<std::vector<std::int64_t>> told, leaders;
        for (const TurnEffect& e : t.effects) {
            if (e.source == kPlanetDestroyed) {
                told.push_back(e.v);
            } else if (e.source == kLeaderLost) {
                leaders.push_back(e.v);
            }
        }
        CHECK(t.planets.u16(0, 0) == (taken ? 0 : 0xFFFF));  // the colony is gone with the weapon, rule or not
        CHECK(t.colonies.i8(0, 0) == (taken ? 1 : -1));
        CHECK(t.stars.i8(0, 0x42) == -1);  // the leader has died
        CHECK(leaders == (taken ? std::vector<std::vector<std::int64_t>>{{0, 0, kLeader}}
                                : std::vector<std::vector<std::int64_t>>{}));
        CHECK(t.planets.u8(0, kKind) == (rule ? 1 : 3));
        CHECK(t.planets.u8(1, kKind) == 3);
        CHECK(told ==
              (rule ? std::vector<std::vector<std::int64_t>>{{0, 0, 1}} : std::vector<std::vector<std::int64_t>>{}));
        CHECK(films.size() == (rule ? 1 : 0));
        CHECK(std::ranges::all_of(films,
                                  [](const auto& f) { return f == std::pair{BattleFilm::Kind::planet_destroyed, 0}; }));
    }
}

// The guardian and a fleet of a person that cannot destroy each other: the battle ends by its 50 rounds (#2111).
TEST_CASE("turn: the switch reaches the battles at the guardian's star", "[sim][turn][fixes]") {
    constexpr int kOrionMark = 0x1EF, kGuardian = 9;
    for (const bool rule : {false, true}) {
        for (const bool at_once : {false, true}) {
            CAPTURE(rule, at_once);
            TurnRules rules = classic_rules();
            apply_rule_fixes(
                rules, rule ? std::vector<std::string>{"fix.combat.guardian_must_fall"} : std::vector<std::string>{});
            TurnState t = empty_state();
            t.num_players = 2;
            t.num_stars = 2;
            t.options.tactical_combat_off = at_once ? 1 : 0;
            t.counts_for_campaign = rule;  // the Remake reports the battle, Classic has no tally
            for (int p = 0; p < 2; ++p) {
                t.players.w8(p, 0x28, p == 0 ? 100 : 3);
                t.players.w16(p, 0x7C7, 0xFFFF);
            }
            for (int c = 0; c < kColonySlotCount; ++c) {
                t.colonies.w8(c, 0, 0xFF);
                t.colonies.w16(c, 2, 0xFFFF);
            }
            for (int s = 0; s < 2; ++s) {
                for (int k = 0; k < 5; ++k) {
                    t.stars.w16(s, 0x4A + 2 * k, 0xFFFF);
                }
            }
            for (int i = 0; i < kShipSlotCount; ++i) {
                t.ships.w8(i, 0x64, 5);
                t.ships.w16(i, 0x65, 0xFFFF);
                t.ships.w16(i, 0x74, 0xFFFF);
            }
            t.num_ships = 2;
            for (int i = 0; i < 2; ++i) {
                t.ships.w8(i, 0x10, 4);
                t.ships.w8(i, 0x13, 1);
                t.ships.w8(i, 0x63, i == 0 ? 0 : kGuardian);
                t.ships.w8(i, 0x64, 0);
                t.ships.w16(i, 0x65, 0);
                t.ships.w16(i, 0x7D, -20000);  // more than 50 rounds can do
            }
            TurnHooks hooks;
            for (int step = 1; step <= kTurnStepCount; ++step) {
                if (step != kStepTurnBattleSearch) {
                    hooks.replace[static_cast<std::size_t>(step)] = [](TurnState&) {};
                }
            }
            int by_hand = 0;
            hooks.tactical_battle = [&by_hand](TurnState&, EconomyState&, const BattleFight&) {
                ++by_hand;
                return -1;  // the rounds ran out
            };
            int films = 0;
            hooks.battle_film = [&films](TurnState&, EconomyState&, const BattleFilm&) { ++films; };
            REQUIRE(run_turn(t, rules, hooks).ok);
            CHECK(by_hand == (at_once ? 0 : 1));
            CHECK(t.players.u8(0, kOrionMark) == (rule ? 0 : 1));
            CHECK(t.ships.u8(1, 0x63) == (rule ? kGuardian : 0));  // it becomes the prize
            CHECK(films == (rule ? 0 : 1));
            // Holding out against the attacking guardian earns no victory (#2589).
            MapCounts counts;
            count_turn(t, counts);
            CHECK(counts.sum(MapCountKind::battle_won, 0, kGuardian) == 0);
            CHECK(counts.sum(MapCountKind::battle_drawn, kGuardian, 0, 0) == (rule ? 1 : 0));
        }
    }
}

// Step 14 with a secret plan of empire 1 against a planet of empire 0, where warships stand. Empires 1 and 7 are
// allies.
TEST_CASE("turn: a secret plan against nobody breaks no alliance with the repair (#1256, #985)", "[sim][turn]") {
    TurnRules rules = classic_rules();
    for (const bool fix : {false, true}) {
        rules.ai.fix_secret_attacks = fix;
        for (const int against : {-1, 0}) {
            CAPTURE(fix, against);
            TurnState t = empty_state();
            t.num_players = 8;
            t.num_stars = t.num_planets = t.num_colonies = 1;
            for (int p = 0; p < 8; ++p) {
                t.players.w8(p, 0x28, p == 1 ? 3 : 100);  // only empire 1 plans
                t.players.w16(p, 0x7C7, 0xFFFF);
                for (int q = 0; q < 8; ++q) {
                    t.players.w8(p, 0x584 + q, 1);
                }
            }
            for (const auto& [p, q] : {std::pair{1, 7}, std::pair{7, 1}}) {
                t.players.w8(p, dip::kTreaty + q, 2);
                t.players.w8(p, dip::kTrade + q, 1);
                t.players.w8(p, dip::kResearch + q, 1);
            }
            t.players.w8(1, 0x5A0, 3);   // without a drive an empire plans nothing
            t.players.w16(1, 0x7C7, 0);  // planet 0, whose colony belongs to empire 0
            t.players.w8(1, 0x7CA, against);
            t.stars.w16(0, 0x4A, 0);
            for (int orbit = 1; orbit < 5; ++orbit) {
                t.stars.w16(0, 0x4A + 2 * orbit, 0xFFFF);
            }
            for (int i = 0; i < kShipSlotCount; ++i) {
                t.ships.w8(i, 0x64, 5);
            }
            std::ranges::fill(t.ai_fleet_data.at_star, std::uint8_t{1});  // the plan's fleet is there
            TurnHooks hooks;
            for (int step = 1; step <= kTurnStepCount; ++step) {
                if (step != kStepAiFleetPass) {
                    hooks.replace[static_cast<std::size_t>(step)] = [](TurnState&) {};
                }
            }
            REQUIRE(run_turn(t, rules, hooks).ok);
            const auto pact = [&t](int p, int q) {
                return std::array{t.players.u8(p, dip::kTreaty + q), t.players.u8(p, dip::kTrade + q),
                                  t.players.u8(p, dip::kResearch + q)};
            };
            const std::array whole{2, 1, 1};
            CHECK(pact(7, 1) == whole);
            CHECK((pact(1, 7) == whole) == (fix || against == 0));  // the original breaks it on one side
            CHECK((t.players.u8(1, dip::kTreaty) >= 4) == (against == 0));
            CHECK((t.players.u8(0, dip::kTreaty + 1) >= 4) == (against == 0));
            CHECK(t.players.i16(1, 0x7C7) == 0);  // the plan stays
        }
    }
}

// Three people and the computer's empire 1, whose fleet stands at its home (star 0); its plan is a planet at star 1.
TEST_CASE("turn: a secret plan sends its fleet against the human it notes unless a lock stops it (#985, #2591)",
          "[sim][turn][campaign]") {
    TurnRules rules = classic_rules();
    enum class Truce { none, classic, ordinary, locked, other_lock, expired };
    struct Try {
        int noted;   // the human of the plan
        int holder;  // who has the planet now
        Truce truce = Truce::none;
        bool fix_owner = false;
    };
    for (const auto& [noted, holder, truce, fix_owner] :
         {Try{0, 0}, Try{2, 2}, Try{3, 3}, Try{-1, 2}, Try{2, 0}, Try{0, 0, Truce::classic}, Try{2, 2, Truce::ordinary},
          Try{2, 2, Truce::locked}, Try{2, 2, Truce::other_lock}, Try{2, 2, Truce::expired}, Try{2, 0, Truce::locked},
          Try{2, 2, Truce::none, true}, Try{2, 0, Truce::none, true}, Try{2, 2, Truce::locked, true},
          Try{2, 0, Truce::locked, true}}) {
        CAPTURE(noted, holder, truce, fix_owner);
        rules.ai.fix_secret_attacks = truce != Truce::classic;
        rules.ai.fix_plan_owner = fix_owner;
        TurnState t = empty_state();
        t.num_players = 4;
        t.num_stars = t.num_planets = t.num_colonies = 2;
        t.num_ships = 1;
        for (int p = 0; p < 4; ++p) {
            t.players.w8(p, 0x28, p == 1 ? 3 : 100);
            t.players.w16(p, 0x7C7, 0xFFFF);
            for (int q = 0; q < 4; ++q) {
                t.players.w8(p, 0x584 + q, 1);
            }
        }
        for (int k = 0; k < 2; ++k) {  // star, planet and colony k
            t.stars.w16(k, 0x0F, 100 + 60 * k);
            t.stars.w16(k, 0x11, 100);
            t.stars.w8(k, 0x29, 0xFF);                              // no wormhole
            t.stars.set_mask(k, 0x38, 1 << (k == 0 ? 1 : holder));  // who has a colony there
            for (int orbit = 0; orbit < 5; ++orbit) {
                t.stars.w16(k, 0x4A + 2 * orbit, orbit == 0 ? k : 0xFFFF);
            }
            t.planets.w16(k, 0, k);
            t.planets.w8(k, 2, k);
            t.colonies.w8(k, 0, k == 0 ? 1 : holder);
            t.colonies.w16(k, 2, k);
        }
        for (int i = 0; i < kShipSlotCount; ++i) {
            t.ships.w8(i, 0x64, 5);
        }
        t.ships.w8(0, 0x63, 1);
        t.ships.w8(0, 0x64, 0);
        t.ships.w16(0, 0x65, 0);
        t.ships.w16(0, 0x67, 100);
        t.ships.w16(0, 0x69, 100);
        t.ships.w16(0, 0x74, 0xFFFF);  // no officer
        t.players.w8(1, 0x5A0, 3);     // speed
        t.players.w16(1, 0x324, 20);   // range
        t.players.w8(1, 0x59E, 0);     // the star where the fleet gathers
        t.players.w16(1, 0x7C7, 1);
        t.players.w8(1, 0x7CA, noted);
        if (truce != Truce::none) {
            t.players.w8_of(1, dip::kTreaty, noted, 3);
            t.players.w8_of(noted, dip::kTreaty, 1, 3);
        }
        if (truce == Truce::other_lock) {
            lock_treaty(t.players, 3, 1, 35020);
        } else if (truce == Truce::locked || truce == Truce::expired) {
            lock_treaty(t.players, noted, 1, truce == Truce::expired ? 35010U : 35020U);
        }
        AiFleetData& fd = t.ai_fleet_data;
        std::ranges::fill(fd.fleet, std::uint8_t{0xFF});
        const auto slot = static_cast<std::size_t>(fd.fleet_row());
        fd.fleet[slot] = fd.fleet[slot + 1] = 0;  // of empire 1 at star 0: the first ship of the list
        fd.ship_list[0] = fd.ship_list[1] = 0;
        fd.ship_list_count = 1;
        std::ranges::fill(fd.at_star, std::uint8_t{1});  // it will have arrived with the next movement
        TurnHooks hooks;
        for (int step = 1; step <= kTurnStepCount; ++step) {
            if (step != kStepAiFleetPass) {
                hooks.replace[static_cast<std::size_t>(step)] = [](TurnState&) {};
            }
        }
        REQUIRE(run_turn(t, rules, hooks).ok);
        const bool dropped =
            fix_owner && noted != holder;  // a planet that has changed hands ends the plan, locked or not
        const bool waits = truce == Truce::locked && !dropped;
        const bool goes = noted == holder && !waits;
        CHECK(t.players.i16(1, 0x7C7) == (dropped ? -1 : 1));
        if (waits) {
            CHECK(t.players.i8(1, 0x7CA) == noted);
        }
        if (truce == Truce::locked) {
            CHECK(t.players.u8_of(1, dip::kTreaty, noted) == 3);
        }
        CHECK((t.ships.u8(0, 0x7F) == 6) == goes);
        CHECK((t.ships.u16(0, 0x65) != 0) == goes);
        for (const int human : {0, 2, 3}) {
            CAPTURE(human);
            const bool war = human == noted && !waits && !dropped;
            CHECK((t.players.u8(1, dip::kTreaty + human) >= 4) == war);
            CHECK((t.players.u8(human, dip::kTreaty + 1) >= 4) == war);
        }
    }
}

TEST_CASE("turn: a colony ship that arrives with a colonise order waits for the player's answer (#204)",
          "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    t.num_players = 1;
    t.num_stars = 1;
    t.num_planets = 1;
    t.num_ships = 1;
    t.num_colonies = 0;
    t.players.w8(0, 0x28, 100);    // a human empire
    t.players.w32(0, 0x32, 1000);  // enough money: no deficit sale of the ship in step 31
    t.planets.w16(0, 0, 0xFFFF);
    t.planets.w8(0, 2, 0);
    t.planets.w8(0, 4, 3);
    t.colonies.w8(0, 1, 0);  // the colony slot reserved for empire 0
    t.ships.w8(0, 0x11, 1);  // colony ship
    t.ships.w8(0, 0x63, 0);
    t.ships.w8(0, 0x64, 2);
    t.ships.w16(0, 0x65, 0);
    t.ships.w16(0, 0x1C, 0);  // the planet of the order
    t.ships.w16(0, 0x24, 1);
    TurnHooks arrive;
    keep_empires(arrive);
    arrive.replace[static_cast<std::size_t>(kStepFleetMovementPass)] = [](TurnState& s) { s.ships.w8(0, 0x64, 0); };
    arrive.replace[static_cast<std::size_t>(kStepSupplyRecallPass)] = [](TurnState&) {};
    REQUIRE(run_turn(t, rules, arrive).ok);
    // The turn founds nothing: the original asks first (the remake's dialog sends a ColoniseShip command).
    CHECK(t.planets.u16(0, 0) == 0xFFFF);
    CHECK(t.ships.u8(0, 0x64) == 0);
    CHECK(t.ships.u16(0, 0x24) == 1);
}

TEST_CASE("turn: fix.turn.economy_step_first runs the economy step before the colony step", "[sim][turn][fixes]") {
    // Classic "None": the call order of 1.31. With the fix: step 31 before step 22, the ten steps keep their order.
    for (const bool fix : {false, true}) {
        TurnRules rules = classic_rules();
        rules.small.fix_economy_step_first = fix;
        TurnState t = empty_state();
        const TurnReport rep = run_turn(t, rules);
        REQUIRE(rep.ok);
        REQUIRE(rep.runs.size() == 51);
        std::vector<int> order;
        for (const auto& run : rep.runs) {
            order.push_back(run.step);
        }
        std::vector<int> expected(51);
        for (int i = 0; i < 51; ++i) {
            expected[static_cast<std::size_t>(i)] = i + 1;
        }
        if (fix) {
            std::rotate(expected.begin() + (kStepTurnColonyStep - 1),
                        expected.begin() + (kStepTurnPlayerEconomyStep - 1),
                        expected.begin() + kStepTurnPlayerEconomyStep);
        }
        CHECK(order == expected);
        CHECK(t.stardate == 35011);
    }
}

TEST_CASE("turn: fix.economy.job_memory switches the colony calculation's job memory off (#223)",
          "[sim][turn][fixes]") {
    // Classic "None": the turn remembers the job values of the last calculated colony while it runs; with the fix it
    // does not. After the turn the memory is gone in both cases (screens and commands calculate without it).
    for (const bool fix : {false, true}) {
        TurnRules rules = classic_rules();
        rules.small.fix_job_memory = fix;
        TurnState t = empty_state();
        std::vector<bool> seen;
        TurnHooks hooks;
        hooks.after_step = [&](TurnState& state, const StepRun&) { seen.push_back(state.economy_shell.job_memory.on); };
        const TurnReport rep = run_turn(t, rules, hooks);
        REQUIRE(rep.ok);
        REQUIRE_FALSE(seen.empty());
        for (const bool on : seen) {
            CHECK(on == !fix);
        }
        CHECK_FALSE(t.economy_shell.job_memory.on);
    }
    // A game of the Remake says that its rating in step 5 does without (#975): the whole turn, and the next one.
    TurnState t = empty_state();
    t.job_memory.in_rating = false;
    std::set<bool> rating;
    TurnHooks hooks;
    hooks.after_step = [&](TurnState& state, const StepRun&) {
        rating.insert(state.economy_shell.job_memory.in_rating);
    };
    REQUIRE(run_turn(t, classic_rules(), hooks).ok);
    CHECK(rating == std::set<bool>{false});
    CHECK_FALSE(t.job_memory.in_rating);
}

TEST_CASE("turn: the event effects reach the other subsystems in step 28 (#210)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    t.num_players = 2;
    t.players.w8(0, 0x28, 100);  // empire 0 human, empire 1 a computer empire
    // Slot 0 (a technology found) new for empire 1 with two technologies, slot 6 (money) new for empire 0.
    t.events.w8(0, 0, 1);
    t.events.w8(0, 1, 1);
    t.events.w16(0, 3, 5);
    t.events.w16(0, 5, 7);
    t.events.w8(6, 0, 0);
    t.events.w8(6, 1, 1);
    t.events.w16(6, 3, 300);
    TurnHooks hooks;
    for (int s = 1; s <= kTurnStepCount; ++s) {
        if (s != kStepEventTurnEffects) {
            hooks.replace[static_cast<std::size_t>(s)] = [](TurnState&) {};
        }
    }
    const TurnReport rep = run_turn(t, rules, hooks);
    REQUIRE(rep.ok);
    CHECK(t.players.u8(1, 0x117 + 5) == 3);
    CHECK(t.players.u8(1, 0x117 + 7) == 3);
    CHECK(t.players.u8(1, 0x323) == 1);  // the gain flag of the technology gain
    CHECK(t.players.u32(0, 0x32) == 300);
    CHECK(t.events.u8(0, 1) == 5);
    CHECK(t.events.u8(6, 1) == 5);
}

namespace {

// Runs only step 28 on `t`.
TurnReport run_event_step(TurnState& t, const TurnRules& rules) {
    TurnHooks hooks;
    for (int s = 1; s <= kTurnStepCount; ++s) {
        if (s != kStepEventTurnEffects) {
            hooks.replace[static_cast<std::size_t>(s)] = [](TurnState&) {};
        }
    }
    return run_turn(t, rules, hooks);
}

// Two empires and one star with one planet in the middle of a small galaxy.
TurnState event_state(std::uint32_t seed) {
    TurnState t = empty_state();
    t.rng.set_seed(seed);
    t.num_players = 2;
    t.players.w8(0, 0x28, 100);
    t.num_stars = 1;
    t.num_planets = 1;
    t.galaxy_width = 506;
    t.galaxy_height = 400;
    t.map_scale = 10;
    t.stars.w16(0, 0x0F, 250);
    t.stars.w16(0, 0x11, 200);
    for (int o = 0; o < 5; ++o) {
        t.stars.w16(0, 0x4A + 2 * o, o == 0 ? 0 : 0xFFFF);
    }
    t.planets.w16(0, 0, 0xFFFF);
    for (int i = 0; i < kShipSlotCount; ++i) {
        t.ships.w8(i, 0x63, 8);  // free slot
        t.ships.w8(i, 0x64, 5);
        t.ships.w16(i, 0x74, 0xFFFF);
    }
    return t;
}

}  // namespace

TEST_CASE("turn: an event brings a monster that flies to its star (#210)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    for (int kind = 19; kind <= 23; ++kind) {
        TurnState t = event_state(77U + static_cast<std::uint32_t>(kind));
        t.monster_names = {"m10", "m11", "m12", "m13", "m14"};
        t.events.w8(kind, 1, 1);
        t.events.w16(kind, 3, 0);
        t.events.w16(kind, 5, -1);
        REQUIRE(run_event_step(t, rules).ok);
        const int type = kind - 9;
        REQUIRE(t.num_ships == 1);
        CHECK(t.ships.u8(0, 0x63) == type);
        CHECK(t.ships.u8(0, 0x5D) == type);
        CHECK(t.ships.u8(0, 0x14) == 1);     // roaming
        CHECK(t.ships.u8(0, 0x64) == 1);     // in flight
        CHECK(t.ships.i16(0, 0x65) == 500);  // to star 0
        CHECK(t.ships.u8(0, 1) == '1');
        CHECK(t.ships.u8(0, 2) == '0' + type - 10);
        const int dx = t.ships.i16(0, 0x67) - 250;
        const int dy = t.ships.i16(0, 0x69) - 200;
        CHECK(std::abs(dx) >= 30);
        CHECK(std::abs(dx) <= 150);
        CHECK(std::abs(dy) >= 30);
        CHECK(std::abs(dy) <= 150);
    }
}

TEST_CASE("turn: an invader ship that leaves a star after the battles can be sent again (#1766)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = event_state(5U);
    t.num_ships = 1;
    t.ships.w8(0, 0x10, 2);  // size of the hull
    t.ships.w8(0, 0x64, 0);  // in orbit of star 0, where nobody lives
    t.ships.w16(0, 0x65, 0);
    t.invaders.built[2] = 3;
    t.invaders.deployed[2] = 3;
    REQUIRE(run_turn(t, rules).ok);
    CHECK(t.ships.u8(0, 0x64) == 5);     // gone from the map
    CHECK(t.invaders.deployed[2] == 2);  // once, not twice
    CHECK(t.invaders.built[2] == 3);
}

TEST_CASE("turn: a running ship loss event takes one ship in flight, its leader changes ships (#210)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    std::set<int> lost;
    for (std::uint32_t seed = 1; seed <= 12; ++seed) {
        TurnState t = event_state(seed * 7919U);
        t.num_ships = 2;
        for (int i = 0; i < 2; ++i) {
            t.ships.w8(i, 0x63, 0);
            t.ships.w8(i, 0x64, 1);
            t.ships.w16(i, 0x65, 500);
            t.ships.w8(i, 0x6C, 4);
        }
        t.ships.w16(0, 0x74, 4);
        t.leaders.w8(4, 0x39, 1);
        t.players.w8(0, 0x1CA, 3);
        t.events.w8(26, 0, 0);
        t.events.w8(26, 1, 2);
        REQUIRE(run_event_step(t, rules).ok);
        const int gone = t.ships.u8(0, 0x64) == 8 ? 0 : 1;
        lost.insert(gone);
        CHECK(t.ships.u8(gone, 0x64) == 8);
        CHECK(t.ships.u8(1 - gone, 0x64) == 1);
        CHECK(t.ships.i16(1 - gone, 0x74) == 4);
    }
    CHECK(lost.size() == 2);
}

TEST_CASE("turn: the star event that runs out kills the star's colonies (#210)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = event_state(99U);
    t.num_colonies = 1;
    t.colonies.w8(0, 0, 0);
    t.colonies.w16(0, 2, 0);
    t.colonies.w8(0, 0x0A, 1);
    t.planets.w16(0, 0, 0);
    t.planets.w8(0, 8, 8);
    t.players.w16(0, 0x29, 0xFFFF);
    t.events.w8(24, 1, 2);
    t.events.w8(24, 2, 1);
    t.events.w16(24, 3, 0);
    t.events.w16(24, 5, 30000);
    t.events.w16(24, 7, 30000);
    REQUIRE(run_event_step(t, rules).ok);
    CHECK(t.colonies.i8(0, 0) == -1);
    CHECK(t.planets.i16(0, 0) == -1);
    CHECK(t.planets.u8(0, 8) == 1);
    CHECK(t.events.u8(24, 1) == 5);
}

TEST_CASE("turn: a battle starts with the missile warning on, as the original's settings do (#235)", "[sim][turn]") {
    const TurnState t;
    CHECK(t.tactical_settings.impact_warning == 1);
    CHECK(t.tactical_settings.speed == 0);
    CHECK(t.tactical_settings.initiative == 0);
}

namespace {

// What a colony of the played turns completes: a new building, spy or freighter fleet, or a ship.
enum class Bought { building, spy, freighters, ship };

// One colony finishes a bought item in the turn; only the colony step (22), the colony calculation before the income
// (30) and the economy step (31) run. `trade`: nothing is queued behind, so the colony falls back to trade goods.
std::int32_t treasury_after(const TurnRules& rules, Bought what, bool trade, TurnState* after = nullptr,
                            bool computer = false) {
    const EconomyRules economy = test::classic_economy_rules();
    EconomyState s = test::make_state(economy_cases::all().front());
    const int owner = s.colonies.i8(0, 0);
    constexpr int kItem = 0x115, kNext = 0x117, kProgress = 0x125, kTreasuryAt = 0x32;
    const int item = what == Bought::building ? 7
                     : what == Bought::spy    ? 0xFFF9
                     : what == Bought::ship   ? 0xFF9B  // -101: the ship in slot 1
                                              : 0xFFF1;
    for (int k = 0; k < 7; ++k) {
        s.colonies.w16(0, kItem + 2 * k, 0xFFFF);
    }
    if (what == Bought::ship) {
        // Twenty frigates in orbit use more command points than the empire has; one more is under construction.
        s.num_ships = 21;
        for (int i = 0; i < 21; ++i) {
            s.ships.w8(i, 0x63, owner);
            s.ships.w8(i, 0x64, i == 1 ? 6 : 0);
            s.ships.w16(i, 0x74, 0xFFFF);
        }
        s.ships.w8(1, 0x11, 1);
        s.ships.w16(1, 0x5E, 50);
        s.ships.w16(1, 0x65, s.planets.u8(s.colonies.i16(0, 2), 2));
        s.players.w16(owner, 0x326 + 0x5E, 50);
    }
    s.players.w32(owner, kTreasuryAt, 1000);
    if (computer) {
        s.players.w8(owner, 0x28, 0);  // not at the computer
    }
    Economy econ(s, economy);
    econ.all_colony_calculations();
    s.colonies.w16(0, kItem, item);
    s.colonies.w16(0, kNext, trade ? 0xFFFF : 22);
    s.colonies.w16(0, kProgress, 2000);  // paid for: it is done in this turn
    econ.all_colony_calculations();      // what the screens calculate after the purchase

    TurnState t = empty_state();
    t.players = s.players;
    t.colonies = s.colonies;
    t.planets = s.planets;
    t.stars = s.stars;
    t.leaders = s.leaders;
    t.events = s.events;
    t.ships = s.ships;
    t.num_players = s.num_players;
    t.num_colonies = s.num_colonies;
    t.num_ships = s.num_ships;
    t.num_stars = 1;
    t.difficulty = s.difficulty;
    for (int p = 0; p < kPlayerSlotCount; ++p) {
        t.players.w8(p, 0xE72, 0xFF);
    }
    TurnHooks hooks;
    for (int step = 1; step <= kTurnStepCount; ++step) {
        if (step != kStepTurnColonyStep && step != 30 && step != kStepTurnPlayerEconomyStep &&
            step != kStepEconColonyPassSecond) {
            hooks.replace[static_cast<std::size_t>(step)] = [](TurnState&) {};
        }
    }
    const TurnReport rep = run_turn(t, rules, hooks);
    REQUIRE(rep.ok);
    CHECK(t.colonies.u16(0, kItem) == (trade ? 0xFFFF : 22));  // the item is done
    if (after != nullptr) {
        *after = t;
    }
    return static_cast<std::int32_t>(t.players.u32(owner, kTreasuryAt));
}

}  // namespace

TEST_CASE("turn: with fix.turn.economy_step_first what is new pays no money back (#495)", "[sim][turn][fixes]") {
    // The order of the played turns: a bought item with trade goods behind it or with another item queued. Treasury
    // 1000 before; the colony's trade goods are 6 BC, the empire's income at the start of the turn is 0, or -150 with
    // the twenty frigates over the command points.
    struct Turn {
        Bought what;
        bool trade;
        std::int32_t none;   // Classic "None" (1.31)
        std::int32_t fixed;  // the income of the start of the turn and nothing else
    };
    const TurnRules none = classic_rules();
    TurnRules fix = classic_rules();
    fix.small.fix_economy_step_first = true;
    for (const Turn& c : {Turn{Bought::building, true, 1007, 1000}, Turn{Bought::building, false, 1001, 1000},
                          Turn{Bought::spy, true, 1006, 1000}, Turn{Bought::spy, false, 1000, 1000},
                          Turn{Bought::freighters, true, 1011, 1000}, Turn{Bought::freighters, false, 1005, 1000},
                          Turn{Bought::ship, true, 856, 850}, Turn{Bought::ship, false, 850, 850}}) {
        CAPTURE(static_cast<int>(c.what), c.trade);
        CHECK(treasury_after(none, c.what, c.trade) == c.none);
        CHECK(treasury_after(fix, c.what, c.trade) == c.fixed);
    }
}

TEST_CASE("turn: a computer empire's new ship is not free for a second turn with the money first (#1764)",
          "[sim][turn][fixes]") {
    // The ship of the played turn above is finished by a computer empire: after the turn it takes its command points
    // and the empire's next booking holds them, with the fix as without it.
    for (const bool fix : {false, true}) {
        CAPTURE(fix);
        TurnRules rules = classic_rules();
        rules.small.fix_economy_step_first = fix;
        TurnState t;
        treasury_after(rules, Bought::ship, false, &t, true);
        const int owner = t.colonies.i8(0, 0);
        REQUIRE(t.players.u8(owner, 0x28) != 100);
        CHECK(t.ships.u8(1, 0x80) == 0);
        CHECK(t.players.i16(owner, 0x3C) == 21);
    }
}

TEST_CASE("turn: natives who would join wait while every colony slot is taken (#1474)", "[sim][turn]") {
    const TurnRules rules = classic_rules();
    TurnState t = empty_state();
    t.num_players = 1;
    t.num_stars = 2;
    t.num_planets = kColonySlotCount + 1;
    t.num_ships = 1;
    t.num_colonies = kColonySlotCount;
    t.players.w8(0, 0x28, 100);  // a human empire
    t.players.w32(0, 0x32, 100000);
    // Planet 0 at star 0 is the natives' world; an outpost stands on each other planet.
    t.stars.w8(0, 0x28, 7);
    for (int k = 0; k < 5; ++k) {
        t.stars.w16(0, 0x4A + 2 * k, k == 0 ? 0 : 0xFFFF);
        t.stars.w16(1, 0x4A + 2 * k, k + 1);
    }
    t.planets.w16(0, 0, 0xFFFF);
    t.planets.w8(0, 2, 0);
    t.planets.w8(0, 4, 3);
    t.planets.w8(0, 5, 3);
    t.planets.w8(0, 8, 8);
    t.planets.w8(0, 0xB, 2);
    t.planets.w8(0, 0xF, 7);
    for (int c = 0; c < kColonySlotCount; ++c) {
        t.planets.w16(c + 1, 0, c);
        t.planets.w8(c + 1, 2, 1);
        t.planets.w8(c + 1, 4, 3);
        t.colonies.w16(c, 2, c + 1);
        t.colonies.w8(c, 6, c == 0 ? 0 : 1);  // the first one is a colony: without any the empire would be out
    }
    t.colonies.w8(0, 0xA, 1);
    t.colonies.w32(0, 0xC, 0x200);
    t.ships.w8(0, 0x64, 0);  // a scout of the empire in orbit of star 0
    t.ships.w16(0, 0x65, 0);
    TurnHooks hooks;
    hooks.replace[static_cast<std::size_t>(kStepSupplyRecallPass)] = [](TurnState&) {};
    for (int turn = 0; turn < 2; ++turn) {
        REQUIRE(run_turn(t, rules, hooks).ok);
        CHECK(t.stars.u8(0, 0x28) == 7);  // still to be found: no report tells of people who join
        CHECK(t.planets.u8(0, 0xF) == 7);
        CHECK(t.planets.u16(0, 0) == 0xFFFF);
    }
    // One outpost is given up.
    constexpr int kFreed = 249;
    t.colonies.w8(kFreed, 0, 0xFF);
    t.colonies.w16(kFreed, 2, 0xFFFF);
    t.planets.w16(kFreed + 1, 0, 0xFFFF);
    SECTION("a free slot: they join") {
        REQUIRE(run_turn(t, rules, hooks).ok);
        CHECK(t.stars.u8(0, 0x28) == 70);  // the mark of the report
        REQUIRE(t.planets.u16(0, 0) == kFreed);
        CHECK(t.colonies.i8(kFreed, 0) == 0);
        CHECK(t.colonies.u8(kFreed, 0xA) > 0);
    }
    SECTION("somebody has settled there while they waited: nothing is told and nobody loses his colony") {
        t.colonies.w8(kFreed, 0, 0);
        t.colonies.w16(kFreed, 2, 0);
        t.colonies.w8(kFreed, 6, 1);
        t.planets.w16(0, 0, kFreed);
        REQUIRE(run_turn(t, rules, hooks).ok);
        CHECK(t.stars.u8(0, 0x28) == 0);
        CHECK(t.planets.u16(0, 0) == kFreed);
        CHECK(t.colonies.u8(kFreed, 6) == 1);
    }
}

TEST_CASE("turn: the lucky research event leaves the surplus where the option says so (#1837)", "[sim][turn]") {
    constexpr int kResearch = 18, kPoints = 0x1EB, kTarget = 0x321, kField = 7, kCollected = 100000;
    for (const bool keep : {false, true}) {
        CAPTURE(keep);
        TurnRules rules = classic_rules();
        rules.research.keep_surplus = keep;
        TurnState t = empty_state();
        std::uint32_t after = 0;
        TurnHooks hooks;
        hooks.before_step = [&after](TurnState& s, int step) {
            if (step == kStepEventTurnEffects) {
                s.num_players = 1;
                s.players.w8(0, kTarget, kField);
                s.players.w32(0, kPoints, kCollected);
                s.events.w8(kResearch, 0, 0);
                s.events.w8(kResearch, 1, ev_new);
            } else if (step == kStepEventTurnEffects + 1) {
                after = s.players.u32(0, kPoints);
            }
        };
        REQUIRE(run_turn(t, rules, hooks).ok);
        const auto cost = static_cast<std::uint32_t>(rules.research.field_cost[kField]);
        CHECK(after == (keep ? kCollected - cost : 0U));
    }
}
