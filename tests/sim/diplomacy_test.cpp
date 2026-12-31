// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Diplomacy (issue #128): rule tables and the C++ port against the generated cases of the models.
#include <array>
#include <cstdint>
#include <string>

#include "diplomacy_core_cases.inc"
#include "diplomacy_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace openmoo2::sim::test {

// Runs one operation of a generated case.
void run_core_op(Diplomacy& d, DiplomacyState& s, const dip_cases::Op& op, DipOutcome& out) {
    (void)s;
    const auto& a = op.args;
    const auto arg = [&a](std::size_t i) { return static_cast<int>(a.at(i)); };
    switch (op.code) {
        case 0:
            out.out = {d.temper(arg(0), arg(1))};
            break;
        case 1:
            out.out = {d.war_partners(arg(0), arg(1))};
            break;
        case 2:
            out.out = {d.contacts_plus_one(arg(0))};
            break;
        case 3:
            out.out = {d.strength_ratio(arg(0), arg(1))};
            break;
        case 4:
            out.out = {d.score_ratio(arg(0), arg(1))};
            break;
        case 5:
            out.out = {d.upkeep_ratio(arg(0), arg(1))};
            break;
        case 6:
            out.out = {d.power_trend(arg(0), arg(1))};
            break;
        case 7:
            out.out = {d.pop_gap(arg(0), arg(1))};
            break;
        case 8:
            out.out = {d.trade_gap(arg(0), arg(1))};
            break;
        case 9:
            out.out = {d.trade_volume_ratio(arg(0), arg(1))};
            break;
        case 10:
            out.out = {d.worst_relation(arg(0), arg(1))};
            break;
        case 11:
            out.out = {d.can_change_treaty(arg(0), arg(1), a.at(2))};
            break;
        case 12:
            d.clamp_rel_all();
            break;
        case 13:
            d.refusal_penalty(arg(0), arg(1));
            break;
        case 14:
            d.clear_unmet();
            break;
        case 15:
            d.relation_event(a.at(0), a.at(1), a.at(2), a.at(3), a.at(4), a.at(5));
            break;
        case 16:
            d.end_research(arg(0), arg(1));
            break;
        case 17:
            d.end_trade(arg(0), arg(1));
            break;
        case 18:
            d.end_tribute(arg(0), arg(1));
            break;
        case 19:
            d.break_treaty(arg(0), arg(1));
            break;
        case 20:
            d.declare_war(arg(0), arg(1));
            break;
        case 21:
            d.make_peace(arg(0), arg(1));
            break;
        case 22:
            d.set_tribute(arg(0), arg(1), a.at(2));
            break;
        case 23:
            d.set_treaty(arg(0), arg(1), arg(2));
            break;
        case 24:
            d.pending_actions();
            break;
        case 25:
            d.pressure_on_humans();
            break;
        case 26:
            d.relax_relations();
            break;
        case 27:
            d.turn_begin();
            break;
        case 28:
            d.turn_start();
            break;
        case 29:
            d.attitude_drift();
            break;
        case 30:
            out.out = {d.answer_class(arg(0), arg(1), a.at(2), arg(3))};
            break;
        case 31:
            d.init_pair_state();
            break;
        default:
            FAIL("diplomacy core operation " << op.code << " is not ported yet");
    }
}

}  // namespace openmoo2::sim::test

TEST_CASE("diplomacy rules: the classic set loads and the tables have their shape", "[diplomacy]") {
    const DipRules r = classic_diplomacy_rules();
    CHECK(r.dip.relation_bias[0] == -50);
    CHECK(r.dip.relation_bias[6] == -70);
    CHECK(r.dip.bond_turns[4] == 50);
    CHECK(r.dip.threat_bias[0] == 40);
    CHECK(r.dip.wish_start[5] == 5);
    // Two tables of the original that must not be mixed up (#1067): asking a person in spite of a bond, and the answer
    // to the end of a treaty.
    CHECK(r.dip.ask_despite_bond_pct == std::array<std::int32_t, kPersonalityValues>{7, 10, 1, 1, 0, 0, 5, 0});
    CHECK(r.dip.treaty_end_pct == std::array<std::int32_t, kPersonalityValues>{100, 50, 50, 100, 50, 20, 0, 0});
}

TEST_CASE("diplomacy rules: a damaged table is an error that names the entry", "[diplomacy]") {
    auto parsed = RuleFile::parse(
        "openmoo2-rules 1\nruleset t\ntable diplomacy.personality 2 8\n 1 2 3 4 5 6 7 8\n 1 2 3 4 5 6 7 8\n",
        "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = DiplomacyRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("diplomacy.personality") != std::string::npos);
    CHECK(rules.error().find("8 x 8") != std::string::npos);
}

TEST_CASE("diplomacy: the core port reproduces the model on the generated cases", "[diplomacy]") {
    const DipRules rules = classic_diplomacy_rules();
    int ops = 0;
    for (const auto& c : dip_cases::core_cases()) {
        CHECK(replay_dip_case(c, rules, run_core_op, true) == 0);
        ops += static_cast<int>(c.ops.size());
    }
    CHECK(ops > 0);
}

TEST_CASE("diplomacy: a changed rule value is noticed by the core cases (negative control)", "[diplomacy]") {
    const DipRules good = classic_diplomacy_rules();
    const auto count_bad = [](const DipRules& rules) {
        int bad = 0;
        for (const auto& c : dip_cases::core_cases()) {
            bad += replay_dip_case(c, rules, run_core_op, false);
        }
        return bad;
    };
    REQUIRE(count_bad(good) == 0);
    DipRules a = good;
    for (auto& v : a.dip.relation_bias) {
        v += 150;
    }
    CHECK(count_bad(a) > 0);
    DipRules b = good;
    b.dip.bond_turns[1] += 1;
    CHECK(count_bad(b) > 0);
    DipRules c = good;
    for (auto& v : c.dip.race_attitude) {
        v += 1;
    }
    CHECK(count_bad(c) > 0);
    DipRules d = good;
    d.dip.wish_start[4] += 1;
    CHECK(count_bad(d) > 0);
}

// What the diplomacy page of the website says about ending a treaty (#2329): the fleets are +0x5EC, both ways.
TEST_CASE("rules pages: an empire as strong as you may answer the end of a tribute with war, not that of a pact",
          "[diplomacy]") {
    constexpr int kHuman = 0, kAi = 1, kEndPact = 1, kEndTribute = 9, kFleet = 0x5EC, kSeeds = 2000;
    const DipRules rules = classic_diplomacy_rules();
    const auto wars = [&rules](int kind, int ai_fleet) {
        int out = 0;
        for (int seed = 1; seed <= kSeeds; ++seed) {
            DiplomacyState s;
            s.core.num_players = 2;
            s.core.rng.set_seed(static_cast<std::uint32_t>(seed) * 7919U);
            s.core.players.w8(kHuman, 0x28, 100);
            s.core.players.w32_of(kAi, kFleet, kHuman, ai_fleet);
            s.core.players.w32_of(kHuman, kFleet, kAi, 100);
            Diplomacy d(s, rules.dip, rules.research);
            d.break_reaction(kind, kHuman, kAi);
            out += s.core.players.u8_of(kAi, 0x627, kHuman) >= 4 ? 1 : 0;
        }
        return out;
    };
    CHECK(wars(kEndPact, 100) == 0);
    const int equal = wars(kEndTribute, 100);
    CHECK(equal > kSeeds / 20);  // about 8 in 100 for this character
    CHECK(equal < kSeeds / 9);
    CHECK(wars(kEndTribute, 130) == 0);  // more than a quarter stronger than the player
    CHECK(wars(kEndPact, 50) > kSeeds / 4);
}

// The encyclopedia and the website (#2817): a computer empire refuses to talk for some turns after a declaration of
// war, on the highest levels, too; then peace can be proposed. The levels differ in the kind of war.
TEST_CASE("rules pages: an empire at war talks again after some turns, on every level", "[diplomacy]") {
    constexpr int kHuman = 0, kAi = 1, kPeace = 3, kTalks = -99;
    const DipRules rules = classic_diplomacy_rules();
    for (const int level : {0, 2, 3, 4}) {
        CAPTURE(level);
        DiplomacyState s;
        s.core.num_players = 2;
        s.core.options.difficulty = level;
        s.core.rng.set_seed(20817);
        s.core.players.w8(kHuman, 0x28, 100);
        s.core.players.w8_of(kHuman, dip::kContact, kAi, 1);
        s.core.players.w8_of(kAi, dip::kContact, kHuman, 1);
        Diplomacy d(s, rules.dip, rules.research);
        d.declare_war(kHuman, kAi);
        CHECK(s.core.players.u8_of(kAi, 0x627, kHuman) == (level < 3 ? 5 : 6));
        CHECK(d.worst_relation(kAi, kHuman) < kTalks);
        int turns = 0;
        while (turns < 100 && d.worst_relation(kAi, kHuman) < kTalks) {
            d.turn_begin();
            d.attitude_drift();
            d.turn_start();
            ++turns;
        }
        CHECK(turns >= 5);
        CHECK(turns <= 11);
        CHECK(d.can_change_treaty(kAi, kHuman, kPeace) == 1);
    }
}
