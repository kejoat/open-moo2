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

// The data pass: all its tables and the star table bytes it changes.
int run_data_stage(bool report, bool perturb) {
    const EconomyRules er = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    int bad = 0;
    for (const auto& c : ai_cases::all()) {
        const EconomyState start = make_ai_state(c);
        EconomyState s = start;
        Ai ai(s, er, rules);
        ai.data_pass(c.stars);
        if (perturb) {
            ai.data().colony[1] = static_cast<std::uint8_t>(ai.data().colony[1] + 1);
        }
        const AiData& d = ai.data();
        std::vector<std::uint8_t> got;
        const auto put = [&got](const auto& arr, std::size_t n) {
            got.insert(got.end(), arr.begin(), arr.begin() + static_cast<std::ptrdiff_t>(n));
        };
        const auto ns = static_cast<std::size_t>(c.stars);
        put(d.colony, static_cast<std::size_t>(c.colonies) * kAiColonyInfo);
        put(d.star, ns * kAiStarInfo);
        put(d.empire, static_cast<std::size_t>(c.players) * kAiEmpireInfo);
        put(d.enroute, ns * 80);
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
                     {"star", ns * kAiStarInfo},
                     {"empire", static_cast<std::size_t>(c.players) * kAiEmpireInfo},
                     {"enroute", ns * 80},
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
        ai.data_pass(c.stars);
        const auto bytes = from_hex(c.strengths.hex);
        std::vector<std::uint16_t> strengths;
        for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
            strengths.push_back(static_cast<std::uint16_t>(bytes[i] | (bytes[i + 1] << 8)));
        }
        const AiNeeds nm = ai.compute_empire_needs(strengths);
        const auto want = from_hex(c.needs.hex);
        const std::vector<std::uint8_t> got(nm.m.begin(), nm.m.end());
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
