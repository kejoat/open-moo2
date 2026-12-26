// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Diplomacy talk (issue #128): the C++ port against the generated cases of diplomacy_talk.py.
#include <cstdint>
#include <set>
#include <string>

#include "diplomacy_support.hpp"
#include "diplomacy_talk_cases.inc"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace openmoo2::sim::test {

// Runs one operation of a generated case.
void run_talk_op(Diplomacy& d, DiplomacyState& s, const dip_cases::Op& op, DipOutcome& out) {
    const auto& a = op.args;
    const auto arg = [&a](std::size_t i) { return static_cast<int>(a.at(i)); };
    switch (op.code) {
        case 0:
            out.out = {d.council_free(arg(0), arg(1)) ? 1 : 0};
            break;
        case 1:
            out.out = {d.tech_price(arg(0))};
            break;
        case 2:
            d.tech_swap();
            break;
        case 3:
            out.out = {d.peace_partner(arg(0))};
            break;
        case 4:
            for (const auto& [k, v] : d.tech_offer_list(arg(0), arg(1), a.at(2), a.at(3), a.at(4) != 0)) {
                out.out.push_back(k);
                out.out.push_back(v);
            }
            break;
        case 5: {
            const auto r = d.offer_assembly(arg(0), arg(1), a.at(2), a.at(3), a.at(4), a.at(5), a.at(6));
            out.out = {r, s.offer_bc, s.offer_tech, s.offer_star, s.offer_treaty};
            break;
        }
        case 6:
            d.war_talk(arg(0), arg(1));
            break;
        case 7:
            out.out = {d.willingness(arg(0), arg(1))};
            break;
        case 8:
            out.out = {d.wish_gate(arg(0), arg(1)) ? 1 : 0};
            break;
        case 9:
            d.clear_wish_pressure(arg(0), arg(1));
            break;
        case 10:
            d.gift_tech(arg(0), arg(1));
            break;
        case 11:
            d.ai_wish(arg(0), arg(1));
            break;
        case 12: {
            const AskChoice c = d.ask_choice(arg(0), arg(1));
            out.out = {c.kind};
            if (c.has_limit) {
                out.out.push_back(c.limit);
                out.out.push_back(c.reason);
            }
            break;
        }
        case 13:
            d.ai_ask_human();
            break;
        case 14: {
            const AudienceReply r = d.audience_answer(arg(0), arg(1), a.at(2));
            out.out = {r.cls,     r.has_message ? r.message : -1, r.out_kind, r.out_treaty, r.out_bc, r.out_star,
                       r.out_tech};
            break;
        }
        default:
            FAIL("diplomacy talk operation " << op.code << " is not ported yet");
    }
}

}  // namespace openmoo2::sim::test

TEST_CASE("diplomacy: the talk port reproduces the model on the generated cases", "[diplomacy]") {
    const DipRules rules = classic_diplomacy_rules();
    int ops = 0;
    for (const auto& c : dip_cases::talk_cases()) {
        CHECK(replay_dip_case(c, rules, run_talk_op, true) == 0);
        ops += static_cast<int>(c.ops.size());
    }
    CHECK(ops > 0);
}

TEST_CASE("diplomacy: a changed rule value is noticed by the talk cases (negative control)", "[diplomacy]") {
    const DipRules good = classic_diplomacy_rules();
    const auto count_bad = [](const DipRules& rules) {
        int bad = 0;
        for (const auto& c : dip_cases::talk_cases()) {
            bad += replay_dip_case(c, rules, run_talk_op, false);
        }
        return bad;
    };
    REQUIRE(count_bad(good) == 0);
    DipRules a = good;
    for (auto& v : a.dip.threat_cap) {
        v += 1;
    }
    CHECK(count_bad(a) > 0);
    DipRules b = good;
    for (auto& v : b.dip.ask_bias) {
        v += 25;
    }
    CHECK(count_bad(b) > 0);
    DipRules c = good;
    for (auto& v : c.dip.ask_despite_bond_pct) {
        v = 100 - v;
    }
    CHECK(count_bad(c) > 0);
    DipRules d = good;
    d.research.field_tier[5] += 3;
    d.research.field_tier[9] += 3;
    d.research.field_tier[20] += 3;
    d.research.field_tier[30] += 3;
    CHECK(count_bad(d) > 0);
}

// With eight empires the original works the price out with the first word of the next field (#1266).
TEST_CASE("diplomacy: the price for a joint war comes from the enemy it is about", "[diplomacy][fixes]") {
    constexpr int kAsks = 1, kAsked = 0, kEnemy = 2;
    // What empire 1 offers empire 0, over many draws; empty = it never asks.
    const auto offers = [](int empires, bool fixed, int stray) {
        DipRules rules = classic_diplomacy_rules();
        rules.dip.fix_joint_war_price = fixed;
        std::set<int> out;
        for (std::uint32_t seed = 1; seed <= 600; ++seed) {
            DiplomacyState s;
            s.core.num_players = empires;
            s.core.rng.set_seed(seed);
            RecordTable& p = s.core.players;
            p.w8(kAsks, dip::kPers, 1);
            p.w16(kAsks, dip::kV817 + 2 * kAsked, 30000);  // it has wanted something for long
            p.w32(kAsks, dip::kUpkeep, 10000);             // no trade treaty instead
            p.w32(kAsked, dip::kUpkeep, 10);
            p.w32(kAsks, dip::kTreasury, 100000);
            for (const int e : {kAsks, kAsked}) {
                p.w8(e, dip::kContact + kEnemy, 1);
            }
            p.w8(kAsks, dip::kAtt + kEnemy, 0x100 - 60);
            p.w8(kAsks, dip::kV717 + kEnemy, 0x20);
            p.w16(kAsks, dip::kV6EF + 2 * kEnemy, 30);
            p.w16(kEnemy, dip::kV6EF + 2 * kAsks, 9);
            p.w16(kAsks, dip::kV6FF, stray);  // of empire 0; the word of a ninth empire would lie here
            Diplomacy d(s, rules.dip, rules.research);
            d.ai_wish(kAsks, kAsked);
            REQUIRE_FALSE(d.failed());
            if (p.u8(kAsks, dip::kEvPool + kAsked) == 0x7D) {
                CHECK(p.u8(kAsks, dip::kV7E4 + kAsked) == kEnemy);
                out.insert(p.u16(kAsks, dip::kOfferWord + 2 * kAsked));
            }
        }
        return out;
    };
    CHECK(offers(8, false, 0).empty());
    CHECK(offers(8, false, 500) == std::set<int>{600});
    CHECK(offers(8, true, 0) == std::set<int>{300});  // three times as strong
    CHECK(offers(8, true, 500) == std::set<int>{300});
    CHECK(offers(7, true, 500).empty());  // as the original: with another number nobody asks
}
