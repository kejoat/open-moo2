// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Research system (issue #121): rule tables and the C++ port against the generated cases of the model.
#include <string>

#include "research_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace openmoo2::sim::test {

// Runs one operation of a generated case.
Outcome run_research_op(Research& r, ResearchState& s, const research_cases::Op& op) {
    (void)s;
    Outcome out;
    const int p = op.player;
    switch (op.code) {
        case 0:
            out.result = r.field_cost(p, static_cast<int>(op.x));
            break;
        case 1:
            out.result = Research::breakthrough_chance(op.x, op.y);
            break;
        case 2: {
            const auto v = r.turns_until(p, op.x);
            out.error = !v.has_value();
            out.result = v.value_or(0);
            break;
        }
        case 3:
            out.result = r.known_cost(p);
            break;
        case 4:
            out.result = r.may_get(p, static_cast<int>(op.x)) ? 1 : 0;
            break;
        case 5:
            out.error = !r.advance_chain(p, static_cast<int>(op.x), static_cast<int>(op.y));
            break;
        case 6:
            r.reveal_app(p, static_cast<int>(op.x));
            break;
        case 7:
            out.error = !r.gain_app(p, static_cast<int>(op.x));
            break;
        case 8:
            out.error = !r.complete_field(p, static_cast<int>(op.x), static_cast<int>(op.y));
            break;
        case 9: {
            const auto v = r.check_breakthrough(p);
            out.error = !v.has_value();
            out.result = v.value_or(false) ? 1 : 0;
            break;
        }
        case 10: {
            const auto v = r.selectable_apps(p);
            out.list.assign(v.begin(), v.end());
        } break;
        case 11:
            out.result = r.hyper_app();
            break;
        case 12: {
            const auto v = r.rival_tiers(p);
            out.list.assign(v.begin(), v.end());
            break;
        }
        case 13:
            out.result = r.tech_value(p, static_cast<int>(op.x), r.rival_tiers(p));
            break;
        case 14: {
            const auto v = r.ai_choose_target_app(p);
            out.error = !v.has_value();
            out.result = v.value_or(0);
            break;
        }
        case 15: {
            const auto v = r.ai_select_target(p);
            out.error = !v.has_value();
            out.result = v.value_or(false) ? 1 : 0;
            break;
        }
        case 16: {
            const auto v = r.human_choices(p);
            out.error = !v.has_value();
            for (const auto& c : v.value_or(std::vector<Research::HumanChoice>{})) {
                out.list.push_back(c.column);
                out.list.push_back(c.field);
                out.list.push_back(static_cast<std::int32_t>(c.apps.size()));
                out.list.insert(out.list.end(), c.apps.begin(), c.apps.end());
            }
            break;
        }
        case 17:
            out.result = r.own_best_tier(p, static_cast<int>(op.x));
            break;
        default:
            FAIL("research operation " << op.code << " is not ported yet");
    }
    return out;
}

}  // namespace openmoo2::sim::test

TEST_CASE("research rules: the classic set loads and the tables have their shape", "[research]") {
    const ResearchRules r = classic_research_rules();
    CHECK(r.field_cost[1] == 400);
    CHECK(r.field_cost[kFirstRepeatField] == 15000);
    CHECK(r.hyper_step == 10000);
    CHECK(r.tier_factor[22] == 12000);
    // the apps of a field are listed in ascending app id order
    for (int f = 1; f < kResearchFields; ++f) {
        int last = 0;
        for (const int a : r.field_apps[static_cast<std::size_t>(f)]) {
            if (a != 0) {
                CHECK(a > last);
                CHECK(r.app_field[static_cast<std::size_t>(a)] == f);
                last = a;
            }
        }
    }
}

TEST_CASE("research rules: a damaged table is an error that names the entry", "[research]") {
    auto parsed = RuleFile::parse("openmoo2-rules 1\nruleset t\ntable research.field 2 3\n 1 2 3\n 4 5 6\n", "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = ResearchRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("research.field") != std::string::npos);
    CHECK(rules.error().find("83 x 3") != std::string::npos);
}

TEST_CASE("research: the port reproduces the model on the generated cases", "[research]") {
    const ResearchRules rules = classic_research_rules();
    int ops = 0;
    for (const auto& c : research_cases::all()) {
        CHECK(replay_case(c, rules, true) == 0);
        ops += static_cast<int>(c.ops.size());
    }
    CHECK(ops > 0);
}

TEST_CASE("research: a changed rule value is noticed by the cases (negative control)", "[research]") {
    const ResearchRules good = classic_research_rules();
    const auto count_bad = [](const ResearchRules& rules) {
        int bad = 0;
        for (const auto& c : research_cases::all()) {
            bad += replay_case(c, rules, false);
        }
        return bad;
    };
    REQUIRE(count_bad(good) == 0);
    ResearchRules a = good;
    a.hyper_step += 1;
    CHECK(count_bad(a) > 0);
    ResearchRules b = good;
    b.field_cost[kFirstRepeatField] += 1;
    CHECK(count_bad(b) > 0);
    ResearchRules c = good;
    c.field_next[3] = (good.field_next[3] + 1) % kResearchFields;
    CHECK(count_bad(c) > 0);
    ResearchRules d = good;
    d.kind_weight[3] += 1;
    CHECK(count_bad(d) > 0);
    ResearchRules e = good;
    e.tier_factor[5] += 1;
    CHECK(count_bad(e) > 0);
    ResearchRules f = good;
    f.column_chain_start[2] = good.column_chain_start[3];
    CHECK(count_bad(f) > 0);
}
