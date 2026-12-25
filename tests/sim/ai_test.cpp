// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The AI colony planner (docs/re/ai-colonies.md, issue #140) against the models original/tools/ai_*.py: generated
// cases per stage, each with a negative control (a changed rule value must make the cases fail).
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <span>

#include "ai_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// Slots of the colonies that exist.
std::vector<int> live_colonies_of(const EconomyState& s) {
    std::vector<int> out;
    for (int c = 0; c < s.num_colonies; ++c) {
        if (s.colonies.i8(c, 0) >= 0) {
            out.push_back(c);
        }
    }
    return out;
}

// The items of original/tools/ai_unit_cases.py ITEMS.
std::vector<int> case_items() {
    std::vector<int> v;
    for (int i = 1; i <= 48; ++i) {
        v.push_back(i);
    }
    for (const int i : {0,   49,  100, -1,  -2,  -3,   -4,   -5,   -6,  -7,  -15,   -37,
                        -38, -50, -51, -52, -55, -100, -101, -103, -20, -16, 0x7FFF}) {
        v.push_back(i);
    }
    return v;
}

// Counts the values that differ between the model's list and ours.
int count_list_mismatches(std::span<const std::int32_t> want, const std::vector<std::int32_t>& got,
                          const std::string& tag, bool report) {
    int bad = want.size() == got.size() ? 0 : 1;
    if (bad != 0 && report) {
        FAIL_CHECK(tag << ": " << got.size() << " values, model " << want.size());
    }
    for (std::size_t i = 0; i < want.size() && i < got.size(); ++i) {
        if (want[i] != got[i]) {
            if (report && bad < 6) {
                FAIL_CHECK(tag << ": value " << i << " got " << got[i] << " model " << want[i]);
            }
            ++bad;
        }
    }
    return bad;
}

// Runs the building stages of all generated cases and counts the differences.
int run_building_stages(const AiRules& rules, bool report) {
    const EconomyRules er = classic_economy_rules();
    int bad = 0;
    for (const auto& c : ai_cases::all()) {
        const EconomyState start = make_ai_state(c);
        const std::string name = c.name;
        {  // can-build
            EconomyState s = start;
            Ai ai(s, er, rules);
            ai.economy().all_colony_calculations();
            std::vector<std::int32_t> got;
            for (const int col : live_colonies_of(s)) {
                for (const int item : case_items()) {
                    got.push_back(ai.can_build(col, item));
                }
            }
            bad += count_list_mismatches(c.can.list, got, name + " can_build", report);
        }
        {  // scores and weights with the injected data pass tables
            EconomyState s = start;
            Ai ai(s, er, rules);
            ai.economy().all_colony_calculations();
            inject_data(ai.data(), c);
            std::vector<std::int32_t> score;
            std::vector<std::int32_t> weights;
            for (const int col : live_colonies_of(s)) {
                for (int b = 0; b < 49; ++b) {
                    score.push_back(ai.building_score(col, b));
                }
                for (const int w : ai.choice_weights(col)) {
                    weights.push_back(w);
                }
            }
            bad += count_list_mismatches(c.score.list, score, name + " building_score", report);
            bad += count_list_mismatches(c.weights.list, weights, name + " weights", report);
        }
        {  // the draw
            EconomyState s = start;
            Ai ai(s, er, rules);
            ai.economy().all_colony_calculations();
            inject_data(ai.data(), c);
            for (int col = s.num_colonies - 1; col >= 0; --col) {
                if (s.colonies.i8(col, 0) >= 0) {
                    ai.choose_colony_building(col);
                }
            }
            bad += count_table_mismatches(start, s, c.choose, name + " choose", report);
            if (s.rng.seed() != c.choose.rng) {
                if (report) {
                    FAIL_CHECK(name << " choose: generator state " << s.rng.seed() << " model " << c.choose.rng);
                }
                ++bad;
            }
        }
    }
    return bad;
}

// The data pass: all its tables and the star table bytes it changes.
int run_data_stage(bool report, bool perturb) {
    const EconomyRules er = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    int bad = 0;
    for (const auto& c : ai_cases::all()) {
        const EconomyState start = make_ai_state(c);
        EconomyState s = start;
        Ai ai(s, er, rules);
        ai.data_pass(c.stars, kLaneRadius);
        if (perturb) {
            ai.data().colony[1] = static_cast<std::uint8_t>(ai.data().colony[1] + 1);
        }
        const AiData& d = ai.data();
        std::vector<std::uint8_t> got;
        const auto put = [&got](const auto& arr, std::size_t n) {
            for (std::size_t i = 0; i < n; ++i) {
                got.push_back(static_cast<std::uint8_t>(arr[i]));
            }
        };
        const auto ns = static_cast<std::size_t>(c.stars);
        put(d.colony, static_cast<std::size_t>(c.colonies) * kAiColonyInfo);
        put(d.star, d.rows.star(c.stars));
        put(d.empire, d.rows.info(c.players, 0));
        put(d.enroute, d.rows.turn(c.stars, 0, 0));
        put(d.enroute_human, ns * 10);
        put(d.range, ns);
        put(d.range_ext, ns);
        const auto want = from_hex(c.data.hex);
        if (want != got) {
            ++bad;
            if (report) {
                std::size_t i = 0;
                while (i < want.size() && i < got.size() && want[i] == got[i]) {
                    ++i;
                }
                const std::array<std::pair<const char*, std::size_t>, 7> sections{
                    {{"colony", static_cast<std::size_t>(c.colonies) * kAiColonyInfo},
                     {"star", d.rows.star(c.stars)},
                     {"empire", d.rows.info(c.players, 0)},
                     {"enroute", d.rows.turn(c.stars, 0, 0)},
                     {"enroute_human", ns * 10},
                     {"range", ns},
                     {"range_ext", ns}}};
                std::size_t rest = i;
                std::size_t k = 0;
                while (k < sections.size() && rest >= sections[k].second) {
                    rest -= sections[k].second;
                    ++k;
                }
                FAIL_CHECK(c.name << " data pass: " << got.size() << " bytes, model " << want.size()
                                  << ", first difference in " << (k < sections.size() ? sections[k].first : "?")
                                  << " at +" << rest << " (got " << (i < got.size() ? static_cast<int>(got[i]) : -1)
                                  << ", model " << (i < want.size() ? static_cast<int>(want[i]) : -1) << ")");
            }
        }
        bad += count_table_mismatches(start, s, c.data, std::string(c.name) + " data pass", report);
    }
    return bad;
}

// The empire needs table from the data pass and the injected ship strengths.
int run_needs_stage(const AiRules& rules, bool report) {
    const EconomyRules er = classic_economy_rules();
    int bad = 0;
    for (const auto& c : ai_cases::all()) {
        EconomyState s = make_ai_state(c);
        Ai ai(s, er, rules);
        ai.data_pass(c.stars, kLaneRadius);
        const auto bytes = from_hex(c.strengths.hex);
        std::vector<std::uint16_t> strengths;
        for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
            strengths.push_back(static_cast<std::uint16_t>(bytes[i] | (bytes[i + 1] << 8)));
        }
        const AiNeeds nm = ai.compute_empire_needs(strengths);
        const auto want = from_hex(c.needs.hex);
        const std::vector<std::uint8_t> got(nm.m.begin(), nm.m.begin() + (kAiNeedsEnd - kAiNeedsBase));
        if (want != got) {
            ++bad;
            if (report) {
                std::size_t i = 0;
                while (i < want.size() && i < got.size() && want[i] == got[i]) {
                    ++i;
                }
                FAIL_CHECK(c.name << " needs: first difference at table byte +0x" << std::hex << i << " (got "
                                  << (i < got.size() ? static_cast<int>(got[i]) : -1) << ", model "
                                  << (i < want.size() ? static_cast<int>(want[i]) : -1) << ")");
            }
        }
        if (s.rng.seed() != c.needs.rng) {
            ++bad;
            if (report) {
                FAIL_CHECK(c.name << " needs: generator state " << s.rng.seed() << " model " << c.needs.rng);
            }
        }
    }
    return bad;
}

// The library sort with the five pop comparators on every colony's pops.
int run_sort_stage(bool report, bool break_sort) {
    const EconomyRules er = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    int bad = 0;
    for (const auto& c : ai_cases::all()) {
        const EconomyState start = make_ai_state(c);
        const auto& list = c.sort.list;
        for (std::size_t i = 0; i < list.size();) {
            const int col = list[i];
            const int which = list[i + 1];
            const int first = list[i + 2];
            const int poll = list[i + 3];
            const int count = list[i + 4];
            EconomyState s = start;
            Ai ai(s, er, rules);
            ai.economy().all_colony_calculations();
            AiEntry e;
            e.c = col;
            e.poll = poll;
            const std::function<int(std::uint32_t, std::uint32_t)> cmps[5] = {
                [&](std::uint32_t a, std::uint32_t b) { return ai.cmp_fixed(a, b); },
                [&](std::uint32_t a, std::uint32_t b) { return ai.cmp_fi(col, a, b); },
                [&](std::uint32_t a, std::uint32_t b) { return ai.cmp_ri(col, a, b); },
                [&](std::uint32_t a, std::uint32_t b) { return ai.cmp_fri(col, a, b); },
                [&](std::uint32_t a, std::uint32_t b) { return ai.cmp_fir(e, a, b); }};
            ai.sort_pops(col, first, count, cmps[which]);
            for (int k = 0; k < count; ++k) {
                auto got = static_cast<std::int64_t>(ai.economy().pop_word(col, first + k));
                if (break_sort) {
                    got ^= (k == count - 1) ? 1 : 0;  // a deliberately wrong result
                }
                const auto want =
                    static_cast<std::int64_t>(static_cast<std::uint32_t>(list[i + 5 + static_cast<std::size_t>(k)]));
                if (got != want) {
                    ++bad;
                    if (report) {
                        FAIL_CHECK(c.name << " sort colony " << col << " comparator " << which << " item " << k);
                    }
                    break;
                }
            }
            i += 5 + static_cast<std::size_t>(count);
        }
    }
    return bad;
}

// before / jobs / plan: the planner of every AI empire, highest first.
int run_planner_stage(int which, const AiRules& rules, bool report) {
    const EconomyRules er = classic_economy_rules();
    int bad = 0;
    for (const auto& c : ai_cases::all()) {
        const ai_cases::Stage& st = which == 0 ? c.before : (which == 1 ? c.jobs : c.plan);
        const EconomyState start = make_ai_state(c);
        EconomyState s = start;
        Ai ai(s, er, rules);
        ai.economy().all_colony_calculations();
        for (int p = 0; p < c.players; ++p) {
            ai.freighter_hint[static_cast<std::size_t>(p)] =
                static_cast<std::int8_t>(st.list[static_cast<std::size_t>(p)]);
        }
        for (int col = 0; col < c.colonies; ++col) {
            ai.priority[static_cast<std::size_t>(col)] =
                static_cast<std::uint8_t>(st.list[static_cast<std::size_t>(c.players + col)]);
        }
        if (which == 2) {
            ai.run_planners(c.stars, kLaneRadius, true);
        } else {
            for (int p = s.num_players - 1; p >= 0; --p) {
                if (s.players.u8(p, 0x28) == 100) {
                    continue;
                }
                ai.collect(p);
                ai.before_jobs(p);
                if (which == 1) {
                    ai.jobs(p, false);
                }
            }
        }
        const std::string tag = std::string(c.name) + (which == 0 ? " before" : (which == 1 ? " jobs" : " plan"));
        bad += count_table_mismatches(start, s, st, tag, report);
        if (s.rng.seed() != st.rng) {
            ++bad;
            if (report) {
                FAIL_CHECK(tag << ": generator state " << s.rng.seed() << " model " << st.rng);
            }
        }
    }
    return bad;
}

}  // namespace

TEST_CASE("ai rules: the classic set loads and every table has its shape", "[ai]") {
    const AiRules r = classic_ai_rules();
    CHECK(r.building_tech[48] == 16);
    CHECK(r.queue_tech[0].building == 39);
    CHECK(r.queue_nothing == 55);
    CHECK(r.base_hits[3] == 120);
}

TEST_CASE("ai rules: a damaged table is an error that names the entry", "[ai]") {
    auto parsed = RuleFile::parse("openmoo2-rules 1\nruleset t\ntable ai.hull_weight 1 2\n 1 2\n", "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = AiRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("ai.building_tech") != std::string::npos);
}

TEST_CASE("ai: can-build, weights and the colony building draw reproduce the model", "[ai]") {
    CHECK(run_building_stages(classic_ai_rules(), true) == 0);
}

TEST_CASE("ai: a changed rule value makes the building stages fail (negative control)", "[ai]") {
    AiRules r = classic_ai_rules();
    r.building_tech[5] = 6;  // another technology enables the building
    CHECK(run_building_stages(r, false) > 0);
}

TEST_CASE("ai: the data pass reproduces the model", "[ai]") {
    CHECK(run_data_stage(true, false) == 0);
}

TEST_CASE("ai: a changed data pass table is detected (negative control)", "[ai]") {
    CHECK(run_data_stage(false, true) > 0);
}

TEST_CASE("ai: the empire needs reproduce the model", "[ai]") {
    CHECK(run_needs_stage(classic_ai_rules(), true) == 0);
}

TEST_CASE("ai: a changed fleet weight changes the needs (negative control)", "[ai]") {
    AiRules r = classic_ai_rules();
    r.hull_weight[3] += 1;
    r.strength_bias[2] += 1;
    CHECK(run_needs_stage(r, false) > 0);
}

TEST_CASE("ai: the library sort with the pop comparators reproduces the model", "[ai]") {
    CHECK(run_sort_stage(true, false) == 0);
}

TEST_CASE("ai: a wrong sort result is detected (negative control)", "[ai]") {
    CHECK(run_sort_stage(false, true) > 0);
}

TEST_CASE("ai: new-tech queues, freighter top-up and buying reproduce the model", "[ai]") {
    CHECK(run_planner_stage(0, classic_ai_rules(), true) == 0);
}

TEST_CASE("ai: the job steps reproduce the model", "[ai]") {
    CHECK(run_planner_stage(1, classic_ai_rules(), true) == 0);
}

TEST_CASE("ai: the whole planner with the data pass and the building choice reproduces the model", "[ai]") {
    CHECK(run_planner_stage(2, classic_ai_rules(), true) == 0);
}

TEST_CASE("ai: a changed queue weight makes the planner stages fail (negative control)", "[ai]") {
    AiRules r = classic_ai_rules();
    r.queue_nothing += 7;
    r.queue_tech[0].weight += 3;
    CHECK(run_planner_stage(0, r, false) > 0);
}

// The levels of the original's check end at 41 people, so a colony that may have 42 never counted as full (#1183).
TEST_CASE("ai: the build check knows that a colony of 42 people has no place for another", "[ai]") {
    constexpr int kPops = 0x0A, kPopList = 0x0C, kBuiltWorker = -5, kFits = 1, kReplaces = 2;
    const EconomyRules er = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    EconomyState s = make_ai_state(ai_cases::all().front());
    const int c = live_colonies_of(s).front();
    const int owner = s.colonies.i8(c, 0), planet = s.colonies.i16(c, 2);
    s.planets.w8(planet, 5, 4);  // the largest size and the best climate
    s.planets.w8(planet, 8, 9);
    s.players.w8(owner, 0x8AC, 1);      // lives below the ground as well
    s.players.w8(owner, 0x117 + 3, 3);  // the technology and the building for more people
    s.players.w8(owner, 0x117 + 8, 3);  // knows how to build a worker
    s.colonies.w8(c, 0x136 + 15, 1);
    for (const int people : {41, 42}) {
        s.colonies.w8(c, kPops, people);
        for (int k = 0; k < people; ++k) {
            s.colonies.w32(
                c, kPopList + 4 * k,
                0x200U | (1U << 7) | (static_cast<std::uint32_t>(owner) << 4) | static_cast<std::uint32_t>(owner));
        }
        Ai ai(s, er, rules);
        ai.economy().all_colony_calculations();
        INFO(people << " people");
        REQUIRE(ai.economy().colony_race_max_pop(c, owner) == 42);
        CHECK(ai.can_build(c, kBuiltWorker) == (people == 42 ? kReplaces : kFits));
    }
}
