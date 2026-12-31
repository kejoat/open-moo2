// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Leaders (issue #129): rule tables and the C++ port against the generated cases of the model.
#include "openmoo2/sim/leaders.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "leaders_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "world_cases.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::world_cases;

namespace {

// The classic rules from data/rules.
LeaderRules classic_leader_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = LeaderRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// Runs the operations of a generated case on the leader port.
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

// Runs all generated cases and counts those that differ from the model.
int count_bad(const LeaderRules& rules, bool report) {
    LeaderAdapter ad{rules};
    int bad = 0;
    for (const auto& c : leaders_cases::all()) {
        bad += replay_case(c, ad, report);
    }
    return bad;
}

}  // namespace

TEST_CASE("leader offers: a reservation lasts until the story releases the leader (#2543)",
          "[leaders][campaign][classic]") {
    const auto rules = classic_leader_rules();
    LeaderState s;
    for (const int id : {0, 1}) {
        s.leaders.w8(id, 0x39, 0xFF);
        s.leaders.w8(id, 0x3A, 0xFF);
    }
    Leaders leaders(s, rules);
    REQUIRE(leaders.offer_candidate(0));
    REQUIRE(s.players.marks().empty());
    reserve_leader(s.players, 0, true);
    CHECK_FALSE(leaders.offer_candidate(0));
    CHECK(leaders.offer_candidate(1));
    reserve_leader(s.players, 0, false);
    CHECK(leaders.offer_candidate(0));
}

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

TEST_CASE("leaders: a computer empire sends its idle leaders to the best ship and the best star (#211)", "[leaders]") {
    const LeaderRules rules = classic_leader_rules();
    LeaderState s;
    s.num_players = 2;
    s.num_stars = 3;
    for (int st = 0; st < 3; ++st) {
        for (int p = 0; p < 8; ++p) {
            s.stars.w8(st, 0x42 + p, 0xFF);
        }
    }
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x3A, 0xFF);
        s.leaders.w16(l, 0x35, 0xFFFF);
    }
    for (int sh = 0; sh < 4; ++sh) {
        s.ships.w8(sh, 0x63, 1);
        s.ships.w16(sh, 0x74, 0xFFFF);
        s.ships.w16(sh, 0x67, 100 + (sh == 3 ? 50 : 0));
        s.ships.w16(sh, 0x69, 100);
    }
    // Ship 2 is the best: as good in every design byte and the larger value word; ship 1 belongs to empire 0.
    s.ships.w16(0, 0x72, 10);
    s.ships.w16(1, 0x72, 90);
    s.ships.w8(1, 0x63, 0);
    s.ships.w16(2, 0x72, 20);
    s.ships.w8(2, 0x10, 1);
    s.ships.w16(3, 0x72, 30);
    // Officer 5 is idle, officer 6 is on ship 0 (a better ship 3 is elsewhere); colony leader 7 is idle with the
    // population skill.
    for (const int l : {5, 6, 7}) {
        s.leaders.w8(l, 0x3A, 1);
        s.leaders.w8(l, 0x39, 0);
    }
    s.leaders.w8(7, 0x23, 1);
    s.leaders.w32(7, 0x2A, 0x10);
    RecordTable colonies{kColonyRecord, kColonySlotCount};
    RecordTable planets{kPlanetRecord, kPlanetSlotCount};
    for (int c = 0; c < 2; ++c) {
        colonies.w8(c, 0, 1);
        colonies.w16(c, 2, c);
        planets.w8(c, 2, c == 0 ? 0 : 2);
        colonies.w8(c, 0xA, c == 0 ? 4 : 7);
    }
    s.players.w16(1, 0x29, 0);
    LeaderAssignTables t;
    t.colonies = &colonies;
    t.planets = &planets;
    t.num_colonies = 2;
    t.num_ships = 4;
    Leaders l(s, rules);
    // Officer 6 on ship 0 first: it is the scan's choice for the idle officer 5 otherwise.
    s.leaders.w8(6, 0x39, 1);
    s.leaders.w16(6, 0x35, 0);
    s.ships.w16(0, 0x74, 6);
    l.ai_assign(1, t);
    CHECK(s.leaders.i16(7, 0x35) == 2);  // the star with the larger population
    CHECK(s.leaders.u8(7, 0x39) == 1);
    CHECK(s.leaders.u8(7, 0x37) == 5);  // not the capital's star
    CHECK(s.stars.u8(2, 0x42 + 1) == 7);
    CHECK(s.leaders.i16(6, 0x35) == 2);  // moved to the better ship at the same place, no travel
    CHECK(s.leaders.u8(6, 0x37) == 0);
    CHECK(s.ships.i16(0, 0x74) == -1);
    CHECK(s.leaders.i16(5, 0x35) == 3);  // the idle officer takes the best ship left
    CHECK(s.leaders.u8(5, 0x37) == 5);
}

TEST_CASE("leaders: an effect runs where the original runs it, with the tables of that moment (#192)", "[leaders]") {
    const LeaderRules rules = classic_leader_rules();
    LeaderState s;
    s.num_players = 1;
    constexpr int kLeader = 7, kGift = 41;
    int gift_at = -1;
    for (int o = 0x23; o < 0x35 && gift_at < 0; ++o) {  // the gift bytes: found by the effect they cause
        LeaderState probe;
        probe.num_players = 1;
        probe.leaders.w8(kLeader, o, kGift);
        Leaders l(probe, rules);
        l.gift_techs(0, kLeader);
        gift_at = probe.effects.empty() ? -1 : o;
    }
    REQUIRE(gift_at > 0);
    s.leaders.w8(kLeader, gift_at, kGift);
    s.leaders.w8(kLeader, gift_at + 1, kGift);  // the same technology twice
    std::vector<int> gained;
    s.on_effect = [&gained](const LeaderEffect& e) { gained.push_back(e.b); };
    s.tech_gate = [&gained](int, int tech) { return std::find(gained.begin(), gained.end(), tech) == gained.end(); };
    Leaders l(s, rules);
    l.gift_techs(0, kLeader);
    CHECK(gained == std::vector<int>{kGift});  // the second gift sees the first gain
    CHECK(s.effects.size() == 1);
}

TEST_CASE("leader rules: the screens print the spy skills as points with the repair (#865)", "[leaders]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = LeaderRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    const LeaderRules shown = with_spy_points(*rules);
    for (std::size_t skill = 0; skill < shown.skills.size(); ++skill) {
        const bool spy = skill == 44 || skill == 45 || skill == 48 || skill == 49;
        CHECK(rules->skills[skill][5] == (spy ? 2 : rules->skills[skill][5]));  // "+%d%%"
        CHECK(shown.skills[skill][5] == (spy ? 1 : rules->skills[skill][5]));   // "+%d"
        CHECK(shown.skills[skill][2] == rules->skills[skill][2]);
    }
}

// What the leaders page of the website says (#2329).
TEST_CASE("rules pages: no leader offers itself in the first five turns", "[leaders]") {
    const LeaderRules rules = classic_leader_rules();
    LeaderState s;
    s.num_players = 1;
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x39, 0xFF);  // nobody is hired yet
        s.leaders.w8(l, 0x3A, 0xFF);
    }
    for (int turns = 0; turns <= 6; ++turns) {
        CAPTURE(turns);
        s.stardate = 35000 + turns;
        CHECK((Leaders(s, rules).offer_chance(0) > 0) == (turns >= 5));
    }
}

TEST_CASE("rules pages: two leaders wait at the most advanced start, one for a race that puts others off",
          "[leaders]") {
    const LeaderRules rules = classic_leader_rules();
    LeaderState s;
    s.num_players = 2;
    s.players.w8(1, 0x8B2, 1);
    s.rng.set_seed(7);
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x39, 0xFF);
        s.leaders.w8(l, 0x3A, 0xFF);
    }
    Leaders(s, rules).initial_offers();
    std::array<int, 2> waiting{};
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        if (s.leaders.u8(l, 0x39) == 4) {
            ++waiting.at(static_cast<std::size_t>(s.leaders.u8(l, 0x3A)));
        }
    }
    CHECK(waiting[0] == 2);
    CHECK(waiting[1] == 1);
}
