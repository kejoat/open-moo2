// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test: the C++ AI planner on the player's real saves against the models original/tools/ai_*.py
// (which equal the original, docs/re/ai-colonies.md). Runs only when OPENMOO2_AI_CASES names a case file written by
// original/tools/ai_save_cases.py and MOO2_SAVE_DIR the folder with the saves. Neither is in the repository; the test
// runs on the owner's PC only.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "ai_support.hpp"
#include "openmoo2/save/economy_state.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
namespace fs = std::filesystem;

namespace {

// The value of an environment variable, empty when it is not set.
std::string env_value(const char* name) {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, name) == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

// One save of the case file with the expected result of each stage.
struct SaveCase {
    std::string name;
    int stars = 0;
    std::string strengths, data, needs;
    std::uint32_t rng_needs = 0;
    std::uint32_t rng = 0;
    std::vector<ai_cases::Diff> diffs;
};

// Parses the case file.
std::vector<SaveCase> read_cases(const std::string& path) {
    std::ifstream in(path);
    std::vector<SaveCase> out;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "save") {
            out.emplace_back();
            ls >> out.back().name;
        } else if (out.empty()) {
            continue;
        } else if (key == "stars") {
            ls >> out.back().stars;
        } else if (key == "strengths") {
            ls >> out.back().strengths;
        } else if (key == "data") {
            ls >> out.back().data;
        } else if (key == "needs") {
            ls >> out.back().needs;
        } else if (key == "rng-needs") {
            ls >> out.back().rng_needs;
        } else if (key == "rng") {
            ls >> out.back().rng;
        } else if (key == "d") {
            int table = 0;
            int rec = 0;
            int off = 0;
            int value = 0;
            ls >> table >> rec >> off >> value;
            out.back().diffs.push_back({static_cast<std::uint8_t>(table), static_cast<std::uint16_t>(rec),
                                        static_cast<std::uint16_t>(off), static_cast<std::uint8_t>(value)});
        }
    }
    return out;
}

}  // namespace

TEST_CASE("ai: the C++ data pass, needs and planner reproduce the models on the player's saves", "[ai][data]") {
    const std::string cases_path = env_value("OPENMOO2_AI_CASES");
    const std::string save_dir = env_value("MOO2_SAVE_DIR");
    if (cases_path.empty() || save_dir.empty()) {
        SKIP("OPENMOO2_AI_CASES and MOO2_SAVE_DIR are not set");
    }
    const EconomyRules er = test::classic_economy_rules();
    const AiRules rules = test::classic_ai_rules();
    const auto cases = read_cases(cases_path);
    REQUIRE_FALSE(cases.empty());
    int compared = 0;
    for (const auto& c : cases) {
        const auto saved = save::read_save_file(fs::path(save_dir) / c.name);
        REQUIRE(saved.has_value());
        auto loaded = save::to_economy_state(*saved, c.name);
        REQUIRE(loaded.has_value());
        const EconomyState start = *loaded;
        REQUIRE(saved->star_count == c.stars);
        const std::uint32_t seed = start.rng.seed();
        {  // data pass and needs on the tables as loaded
            EconomyState s = start;
            Ai ai(s, er, rules);
            ai.data_pass(c.stars, test::kLaneRadius);
            const AiData& d = ai.data();
            std::vector<std::uint8_t> got;
            const auto put = [&got](const auto& arr, std::size_t n) {
                for (std::size_t i = 0; i < n; ++i) {
                    got.push_back(static_cast<std::uint8_t>(arr[i]));
                }
            };
            const auto ns = static_cast<std::size_t>(c.stars);
            put(d.colony, static_cast<std::size_t>(s.num_colonies) * kAiColonyInfo);
            put(d.star, d.rows.star(c.stars));
            put(d.empire, d.rows.info(s.num_players, 0));
            put(d.enroute, d.rows.turn(c.stars, 0, 0));
            put(d.enroute_human, ns * 10);
            put(d.range, ns);
            put(d.range_ext, ns);
            CHECK(test::from_hex(c.data) == got);
            const auto sb = test::from_hex(c.strengths);
            std::vector<std::uint16_t> strengths;
            for (std::size_t i = 0; i + 1 < sb.size(); i += 2) {
                strengths.push_back(static_cast<std::uint16_t>(sb[i] | (sb[i + 1] << 8)));
            }
            s.rng.set_seed(seed);
            const AiNeeds nm = ai.compute_empire_needs(strengths);
            CHECK(test::from_hex(c.needs) ==
                  std::vector<std::uint8_t>(nm.m.begin(), nm.m.begin() + (kAiNeedsEnd - kAiNeedsBase)));
            CHECK(s.rng.seed() == c.rng_needs);
        }
        {  // the planner of one turn
            EconomyState s = start;
            Ai ai(s, er, rules);
            ai.economy().all_colony_calculations();
            s.rng.set_seed(seed);
            ai.run_planners(c.stars, test::kLaneRadius, true);
            ai_cases::Stage stage{c.diffs, c.rng, {}, ""};
            CHECK(test::count_table_mismatches(start, s, stage, c.name + " planner") == 0);
            CHECK(s.rng.seed() == c.rng);
            CHECK(s.faults() == 0);
        }
        ++compared;
    }
    std::cout << "ai save parity: " << compared << " saves compared (data pass, needs, planner of one turn)\n";
}
