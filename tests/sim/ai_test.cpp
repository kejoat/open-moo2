// The AI colony planner (docs/re/ai-colonies.md, issue #140) against the models original/tools/ai_*.py: generated
// cases per stage, each with a negative control (a changed rule value must make the cases fail).
#include <catch2/catch_test_macros.hpp>

#include "ai_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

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

int count_list_mismatches(const std::vector<std::int32_t>& want, const std::vector<std::int32_t>& got,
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

}  // namespace

TEST_CASE("ai rules: the classic set loads and every table has its shape", "[ai]") {
    const AiRules r = classic_ai_rules();
    CHECK(r.building_tech[48] == 16);
    CHECK(r.buy_rate[2] == 10);
    CHECK(r.queue_tech[0].building == 39);
    CHECK(r.queue_nothing == 55);
}

TEST_CASE("ai rules: a damaged table is an error that names the entry", "[ai]") {
    auto parsed = RuleFile::parse("openmoo2-rules 1\nruleset t\ntable ai.buy_rate 1 2\n 1 2\n", "t.rules");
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
