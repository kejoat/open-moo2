// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Diplomacy AI initiative (issue #128): the C++ port against the generated cases of diplomacy_ai.py.
#include <catch2/generators/catch_generators.hpp>
#include <set>
#include <string>

#include "diplomacy_ai_cases.inc"
#include "diplomacy_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace openmoo2::sim::test {

// Runs one operation of a generated case.
void run_ai_op(Diplomacy& d, DiplomacyState& s, const dip_cases::Op& op, DipOutcome& out) {
    const auto& a = op.args;
    const auto arg = [&a](std::size_t i) { return static_cast<int>(a.at(i)); };
    const auto talks = [&s, &out]() {
        for (const auto& [i, third] : s.peace_talks) {
            out.out.push_back(i);
            out.out.push_back(third);
        }
    };
    switch (op.code) {
        case 0:
            d.ai_react_events();
            break;
        case 1:
            d.scare_events();
            break;
        case 2:
            d.ally_attacked(arg(0), arg(1));
            break;
        case 3:
            d.ally_conflict();
            break;
        case 4:
            d.ai_treaties();
            break;
        case 5:
            d.ai_peace();
            talks();
            break;
        case 6:
            d.war_planner();
            break;
        case 7:
            d.war_counter_message(arg(0), arg(1), a.at(2));
            break;
        case 8:
            d.react_to_event(arg(0), arg(1));
            break;
        case 9:
            d.pact_event_message(arg(0), arg(1));
            break;
        case 10:
            d.ally_war_message(arg(0), arg(1));
            break;
        case 11:
            d.ally_peace_message(arg(0), arg(1));
            break;
        case 12:
            d.ai_messages();
            break;
        case 13:
            d.ai_planners();
            talks();
            break;
        default:
            FAIL("diplomacy AI operation " << op.code << " is not ported yet");
    }
}

}  // namespace openmoo2::sim::test

TEST_CASE("diplomacy: the AI port reproduces the model on the generated cases", "[diplomacy]") {
    const DipRules rules = classic_diplomacy_rules();
    int ops = 0;
    for (const auto& c : dip_cases::ai_cases()) {
        CHECK(replay_dip_case(c, rules, run_ai_op, true) == 0);
        ops += static_cast<int>(c.ops.size());
    }
    CHECK(ops > 0);
}

TEST_CASE("diplomacy: a changed rule value is noticed by the AI cases (negative control)", "[diplomacy]") {
    const DipRules good = classic_diplomacy_rules();
    const auto count_bad = [](const DipRules& rules) {
        int bad = 0;
        for (const auto& c : dip_cases::ai_cases()) {
            bad += replay_dip_case(c, rules, run_ai_op, false);
        }
        return bad;
    };
    REQUIRE(count_bad(good) == 0);
    DipRules a = good;
    for (auto& v : a.dip.threat_bias) {
        v += 40;
    }
    CHECK(count_bad(a) > 0);
    DipRules b = good;
    for (auto& v : b.dip.relation_bias) {
        v += 30;
    }
    CHECK(count_bad(b) > 0);
    DipRules c = good;
    for (auto& v : c.dip.offer_chance) {
        v = 100 - v;
    }
    CHECK(count_bad(c) > 0);
    DipRules d = good;
    for (auto& v : d.dip.bond_turns) {
        v += 1;
    }
    CHECK(count_bad(d) > 0);
}

TEST_CASE("secret plans: with the repair every plan notes the empire it is against, and nothing else changes (#985)",
          "[diplomacy][fixes]") {
    // The generated cases of the original's routines in which a plan is made.
    const DipRules classic = classic_diplomacy_rules();
    DipRules repaired = classic;
    const bool owner = GENERATE(false, true);  // fix.ai.plan_owner needs the number, too (#2668)
    CAPTURE(owner);
    repaired.dip.fix_secret_attacks = !owner;
    repaired.dip.fix_plan_owner = owner;
    int plans = 0;
    for (const auto& c : dip_cases::ai_cases()) {
        for (const auto& op : c.ops) {
            if (op.code != 7 || op.error) {
                continue;
            }
            for (const int noted : {0, 0xFF}) {  // before the first plan of a game, and after it
                DiplomacyState off = make_dip_state(c);
                const int a = static_cast<int>(op.args.at(0));
                const int b = static_cast<int>(op.args.at(1));
                off.core.players.w16(a, dip::kPlan, 0xFFFF);
                off.core.players.w8(a, dip::kPlanAgainst, noted);
                DiplomacyState on = off;
                Diplomacy(off, classic.dip, classic.research).war_counter_message(a, b, op.args.at(2));
                Diplomacy(on, repaired.dip, repaired.research).war_counter_message(a, b, op.args.at(2));
                const bool planned = off.core.players.i16(a, dip::kPlan) != -1;
                plans += planned ? 1 : 0;
                INFO("case " << c.name << ", empire " << a << " against " << b << ", planned " << planned);
                CHECK(off.core.players.u8(a, dip::kPlanAgainst) == noted);
                CHECK(on.core.players.u8(a, dip::kPlanAgainst) == (planned ? b : noted));
                on.core.players.w8(a, dip::kPlanAgainst, noted);
                CHECK(on.core.players.bytes() == off.core.players.bytes());
                CHECK(on.core.rng.seed() == off.core.rng.seed());
            }
        }
    }
    CHECK(plans > 0);
}

TEST_CASE("secret plans: the wish of a computer empire turns into a plan against each of several humans (#985)",
          "[diplomacy][fixes]") {
    const DipRules classic = classic_diplomacy_rules();
    DipRules repaired = classic;
    // Any of the switches: a plan of revenge that has noted B must not leave B in a later plan against A (#2583), and
    // whoever asks later whose the planet is needs the right one (#2668).
    const int which = GENERATE(0, 1, 2);
    CAPTURE(which);
    repaired.dip.fix_secret_attacks = which == 0;
    repaired.dip.fix_revenge_plan = which == 1;
    repaired.dip.fix_plan_owner = which == 2;
    std::set<int> victims;
    for (const auto& c : dip_cases::ai_cases()) {
        DiplomacyState start = make_dip_state(c);
        RecordTable& pl = start.core.players;
        const int n = start.core.num_players;
        for (int p = 0; p < n; ++p) {
            pl.w8(p, dip::kCtl, p < n - 1 ? 100 : 3);  // the last empire is the computer's
            pl.w8(p, dip::kElim, 0);
            pl.w16(p, dip::kPlan, 0xFFFF);
            pl.w8(p, dip::kPlanAgainst, 0xFF);
            for (int q = 0; q < n; ++q) {
                pl.w8(p, dip::kTreaty + q, 0);
                pl.w8(p, dip::kPrevTreaty + q, 0);
                pl.w8(p, dip::kBond + q, 0);
                pl.w8(p, dip::kContact + q, 1);
                pl.w8(p, dip::kOwn + q, 1);
                pl.w8(p, dip::kV88F + q, 100);  // they have not talked for long
                pl.w16(p, dip::kMemTarget + 2 * q, 10 + q);
                pl.w16(p, dip::kMemCount + 2 * q, 5);
                pl.w32(p, dip::kMemValue + 4 * q, 100000);
            }
        }
        for (std::uint32_t seed = 1; seed <= 60; ++seed) {
            DiplomacyState off = start;
            off.core.rng.set_seed(seed * 7919);
            DiplomacyState on = off;
            Diplomacy(off, classic.dip, classic.research).ai_ask_human();
            Diplomacy(on, repaired.dip, repaired.research).ai_ask_human();
            const int a = n - 1;
            const int planet = off.core.players.i16(a, dip::kPlan);
            CHECK(off.core.players.i8(a, dip::kPlanAgainst) == -1);
            CHECK(on.core.players.i8(a, dip::kPlanAgainst) == (planet == -1 ? -1 : planet - 10));
            if (planet != -1) {
                victims.insert(planet - 10);
            }
            on.core.players.w8(a, dip::kPlanAgainst, 0xFF);
            CHECK(on.core.players.bytes() == off.core.players.bytes());
            CHECK(on.core.rng.seed() == off.core.rng.seed());
        }
    }
    CHECK(victims.size() >= 2);
}

TEST_CASE("secret plans: a plan of revenge lasts into the next turns with the repair only (#2583)",
          "[diplomacy][fixes]") {
    const DipRules classic = classic_diplomacy_rules();
    DipRules repaired = classic;
    repaired.dip.fix_revenge_plan = true;
    int plans = 0;
    for (const auto& c : dip_cases::ai_cases()) {
        for (const auto& op : c.ops) {
            if (op.code != 7 || op.error) {
                continue;
            }
            const int a = static_cast<int>(op.args.at(0));
            const int b = static_cast<int>(op.args.at(1));
            for (const int timer : {0, 1, 5, 28}) {
                DiplomacyState off = make_dip_state(c);
                off.core.players.w8(a, dip::kCtl, 3);
                off.core.players.w8(a, dip::kElim, 0);
                off.core.players.w16(a, dip::kPlan, 0xFFFF);
                off.core.players.w8(a, dip::kV816, timer);
                off.core.players.w8(a, dip::kPlanAgainst, 0xFF);  // as after the first secret attack
                DiplomacyState on = off;
                Diplomacy(off, classic.dip, classic.research).war_counter_message(a, b, op.args.at(2));
                Diplomacy(on, repaired.dip, repaired.research).war_counter_message(a, b, op.args.at(2));
                const int plan = off.core.players.i16(a, dip::kPlan);
                INFO("case " << c.name << ", empire " << a << " against " << b << ", timer " << timer << ", plan "
                             << plan);
                // The wait changes and whom the plan is against, only where a plan was made; nothing is drawn for it.
                // Without that number a fleet's arrival would declare war on nobody and break a pact with another.
                CHECK(off.core.players.i8(a, dip::kPlanAgainst) == -1);
                CHECK(on.core.players.i8(a, dip::kPlanAgainst) == (plan == -1 ? -1 : b));
                CHECK(off.core.players.u8(a, dip::kV816) == timer);
                CHECK(on.core.players.u8(a, dip::kV816) == (plan == -1 ? timer : std::max(timer, 21)));
                CHECK(on.core.rng.seed() == off.core.rng.seed());
                DiplomacyState same = on;
                same.core.players.w8(a, dip::kV816, timer);
                same.core.players.w8(a, dip::kPlanAgainst, 0xFF);
                CHECK(same.core.players.bytes() == off.core.players.bytes());
                if (plan == -1) {
                    continue;
                }
                ++plans;
                // The next turn: the waits count down, then the planners begin. A fleet leaves only after that.
                Diplomacy next_off(off, classic.dip, classic.research);
                next_off.turn_start();
                next_off.ai_ask_human();
                Diplomacy next_on(on, repaired.dip, repaired.research);
                next_on.turn_start();
                next_on.ai_ask_human();
                CHECK(off.core.players.i16(a, dip::kPlan) == (timer <= 1 ? -1 : plan));
                CHECK(on.core.players.i16(a, dip::kPlan) == plan);
                // Turn after turn: 20 of them are left for a fleet, or as many as an earlier wait gives.
                int turns = 0;
                for (; turns < 60 && on.core.players.i16(a, dip::kPlan) == plan; ++turns) {
                    on.core.players.w8(a, dip::kElim, 0);
                    Diplomacy later(on, repaired.dip, repaired.research);
                    later.turn_start();
                    later.ai_ask_human();
                }
                CHECK(turns == std::max(timer, 21) - 1);
            }
        }
    }
    CHECK(plans > 0);
}
