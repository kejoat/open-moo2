// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Leaders (issue #129): rule tables and the C++ port against the generated cases of the model.
#include "openmoo2/sim/leaders.hpp"

#include <filesystem>
#include <string>

#include "leaders_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "world_cases.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::world_cases;

namespace {

LeaderRules classic_leader_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = LeaderRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

struct LeaderAdapter {
    const LeaderRules& rules;

    LeaderState make(const Case& c) const {
        LeaderState s;
        s.num_players = static_cast<int>(c.params[0]);
        s.num_stars = static_cast<int>(c.params[1]);
        s.stardate = c.params[2];
        const int gate_mod = static_cast<int>(c.params[3]);
        if (gate_mod != 0) {
            s.tech_gate = [gate_mod](int p, int t) { return (p + t) % gate_mod != 0; };
        }
        s.rng.set_seed(c.seed);
        load_chunks(s.players, c.tables[0]);
        load_chunks(s.leaders, c.tables[1]);
        load_chunks(s.ships, c.tables[2]);
        load_chunks(s.stars, c.tables[3]);
        return s;
    }
    static std::vector<const RecordTable*> tables(const LeaderState& s) {
        return {&s.players, &s.leaders, &s.ships, &s.stars};
    }
    static std::uint32_t rng(const LeaderState& s) { return s.rng.seed(); }
    static std::vector<std::vector<std::int32_t>> effects(const LeaderState& s) {
        std::vector<std::vector<std::int32_t>> out;
        for (const auto& e : s.effects) {
            out.push_back({static_cast<std::int32_t>(e.kind), e.a, e.b});
        }
        return out;
    }
    Outcome run(LeaderState& s, const Op& op) const {
        Leaders l(s, rules);
        Outcome out;
        const int a = static_cast<int>(op.a);
        const int b = static_cast<int>(op.b);
        const int c = static_cast<int>(op.c);
        const int d = static_cast<int>(op.d);
        switch (op.code) {
            case 0:
                out.result = l.level_of_experience(a, b != 0);
                break;
            case 1:
                out.result = l.officer_level(a);
                break;
            case 2:
                out.result = l.level_for_roll(a);
                break;
            case 3:
                out.result = l.count_kind(a, b);
                break;
            case 4:
                out.result = l.offer_chance(a);
                break;
            case 5:
                out.result = l.offer_candidate(a) ? 1 : 0;
                break;
            case 6:
                out.result = l.offer_pick(a);
                break;
            case 7:
                out.result = l.offer_make(a);
                break;
            case 8:
                l.offer_roll(a);
                break;
            case 9:
                l.add_experience(a, b, c);
                break;
            case 10:
                l.experience_pass();
                break;
            case 11:
                l.reset_experience(a);
                break;
            case 12:
                l.release(a);
                break;
            case 13:
                l.timers();
                break;
            case 14:
                l.unassign(a);
                break;
            case 15:
                l.die(a);
                break;
            case 16:
                l.clear_limbo();
                break;
            case 17:
                l.gift_techs(a, b);
                break;
            case 18:
                l.commit(a, b, c != 0);
                break;
            case 19:
                l.assign_colony(a, b, c, d);
                break;
            case 20:
                l.assign_ship(a, b, c);
                break;
            case 21:
                out.result = l.famous_bonus(a);
                break;
            case 22:
                out.result = l.officer_cost(a, b);
                break;
            case 23:
                out.result = l.ai_wants_leader(a, b) ? 1 : 0;
                break;
            case 24:
                out.result = l.rescue_marooned(a, b) ? 1 : 0;
                break;
            case 25:
                l.ai_offers();
                break;
            case 26:
                l.initial_offers();
                break;
            case 27:
                l.turn();
                break;
            default:
                FAIL("leader operation " << static_cast<int>(op.code) << " is not ported");
        }
        return out;
    }
};

int count_bad(const LeaderRules& rules, bool report) {
    LeaderAdapter ad{rules};
    int bad = 0;
    for (const auto& c : leaders_cases::all()) {
        bad += replay_case(c, ad, report);
    }
    return bad;
}

}  // namespace

TEST_CASE("leader rules: the classic set loads and the tables have their shape", "[leaders]") {
    const LeaderRules r = classic_leader_rules();
    CHECK(r.level_start[5] == 1000);
    CHECK(r.offer_lifetime == 29);
    CHECK(r.max_per_kind == 4);
    CHECK(r.gov_gift_tech[2] == 65);
}

TEST_CASE("leader rules: a damaged table is an error that names the entry", "[leaders]") {
    auto parsed = RuleFile::parse("openmoo2-rules 1\nruleset t\ntable leaders.level_start 1 3\n 1 2 3\n", "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = LeaderRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("leaders.start_stardate") != std::string::npos);
    auto bad = RuleFile::parse(
        "openmoo2-rules 1\nruleset t\nvalue leaders.start_stardate 35000\ntable leaders.level_start 1 6\n 0 60 50 300 "
        "500 1000\n",
        "t.rules");
    REQUIRE(bad.has_value());
    const auto bad_rules = LeaderRules::from_rule_file(*bad);
    REQUIRE_FALSE(bad_rules.has_value());
    CHECK(bad_rules.error().find("leaders.level_start") != std::string::npos);
}

TEST_CASE("leaders: the port reproduces the model on the generated cases", "[leaders]") {
    const LeaderRules rules = classic_leader_rules();
    int ops = 0;
    for (const auto& c : leaders_cases::all()) {
        ops += static_cast<int>(c.ops.size());
    }
    CHECK(ops > 0);
    CHECK(count_bad(rules, true) == 0);
}

TEST_CASE("leaders: a changed rule value is noticed by the cases (negative control)", "[leaders]") {
    const LeaderRules good = classic_leader_rules();
    REQUIRE(count_bad(good, false) == 0);
    const auto changed = [&](auto edit) {
        LeaderRules r = good;
        edit(r);
        return count_bad(r, false);
    };
    CHECK(changed([](LeaderRules& r) { r.level_start[2] += 1; }) > 0);
    CHECK(changed([](LeaderRules& r) { r.offer_lifetime -= 1; }) > 0);
    CHECK(changed([](LeaderRules& r) { r.max_per_kind -= 1; }) > 0);
    CHECK(changed([](LeaderRules& r) { r.first_offer_turn += 1; }) > 0);
    CHECK(changed([](LeaderRules& r) { r.hero_value_a += 10; }) > 0);
    CHECK(changed([](LeaderRules& r) { r.cost_scale += 1; }) > 0);
    CHECK(changed([](LeaderRules& r) { r.gov_gift_tech[1] += 1; }) > 0);
    CHECK(changed([](LeaderRules& r) { r.ai_hire_margin += 1000; }) > 0);
    CHECK(changed([](LeaderRules& r) { r.shuffle_a_swaps += 1; }) > 0);
    CHECK(changed([](LeaderRules& r) { r.range_base += 1; }) > 0);
}
