// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Diplomacy AI initiative (issue #128): the C++ port against the generated cases of diplomacy_ai.py.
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
