// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test: the C++ research code on the player's real saves against the model
// original/tools/research.py. Runs only when OPENMOO2_RESEARCH_CASES names a case file written by
// original/tools/research_save_cases.py and MOO2_SAVE_DIR the folder with the saves. Neither is in the repository; the
// test runs on the owner's PC only.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/save/research_state.hpp"
#include "research_support.hpp"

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

// What the model did in one stage on a save.
struct Stage {
    bool error = false;
    std::uint32_t rng = 0;
    std::vector<std::pair<int, int>> effects;  // kind, value
    std::vector<research_cases::Diff> diffs;
};
// The model's list of choices for a human.
struct HumanList {
    bool error = false;
    std::vector<int> list;
};
// One save of the case file with the expected result of each stage.
struct SaveCase {
    std::string name;
    Stage turn;
    Stage ai;
    std::map<int, HumanList> human;
};

// Parses the case file.
std::vector<SaveCase> read_cases(const std::string& path) {
    std::ifstream in(path);
    std::vector<SaveCase> out;
    std::string line;
    Stage* stage = nullptr;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "save") {
            out.emplace_back();
            ls >> out.back().name;
            stage = nullptr;
        } else if (key == "stage" && !out.empty()) {
            std::string which;
            ls >> which;
            stage = which == "turn" ? &out.back().turn : which == "ai" ? &out.back().ai : nullptr;
        } else if (key == "error" && stage != nullptr) {
            stage->error = true;
        } else if (key == "rng" && stage != nullptr) {
            ls >> stage->rng;
        } else if (key == "effect" && stage != nullptr) {
            int kind = 0;
            int player = 0;
            int value = 0;
            ls >> kind >> player >> value;
            stage->effects.emplace_back(kind, value);
        } else if (key == "d" && stage != nullptr) {
            int player = 0;
            int off = 0;
            int value = 0;
            ls >> player >> off >> value;
            stage->diffs.push_back(
                {static_cast<std::uint8_t>(player), static_cast<std::uint16_t>(off), static_cast<std::uint8_t>(value)});
        } else if (key == "human" && !out.empty()) {
            int player = 0;
            std::string n;
            ls >> player >> n;
            HumanList h;
            if (n == "error") {
                h.error = true;
            } else {
                int v = 0;
                while (ls >> v) {
                    h.list.push_back(v);
                }
            }
            out.back().human[player] = h;
        }
    }
    return out;
}

// Checks a stage against the model: changed record bytes, generator state, effects (kind and value).
void expect_stage(const ResearchState& start, const ResearchState& got, const Stage& want, const std::string& tag) {
    std::vector<std::uint8_t> bytes = start.players.bytes();
    const auto size = static_cast<std::size_t>(start.players.record_size());
    for (const auto& d : want.diffs) {
        bytes[static_cast<std::size_t>(d.player) * size + d.off] = d.value;
    }
    CHECK(bytes == got.players.bytes());
    CHECK(got.rng.seed() == want.rng);
    std::vector<std::pair<int, int>> eff;
    for (const auto& e : got.effects) {
        eff.emplace_back(static_cast<int>(e.kind), e.value);
    }
    CHECK(eff == want.effects);
    INFO(tag);
}

}  // namespace

TEST_CASE("research: the C++ turn, AI choice and human list reproduce the model on the player's saves",
          "[research][data]") {
    const std::string cases_path = env_value("OPENMOO2_RESEARCH_CASES");
    const std::string save_dir = env_value("MOO2_SAVE_DIR");
    if (cases_path.empty() || save_dir.empty()) {
        SKIP("OPENMOO2_RESEARCH_CASES and MOO2_SAVE_DIR are not set");
    }
    const ResearchRules rules = test::classic_research_rules();
    const auto cases = read_cases(cases_path);
    REQUIRE_FALSE(cases.empty());
    int compared = 0;
    for (const auto& c : cases) {
        const auto saved = save::read_save_file(fs::path(save_dir) / c.name);
        REQUIRE(saved.has_value());
        auto loaded = save::to_research_state(*saved, c.name);
        REQUIRE(loaded.has_value());
        const ResearchState start = *loaded;
        {
            ResearchState s = start;
            Research r(s, rules);
            bool error = false;
            for (int p = s.num_players - 1; p >= 0; --p) {
                error = error || !r.check_breakthrough(p).has_value();
            }
            CHECK(error == c.turn.error);
            if (!error) {
                expect_stage(start, s, c.turn, c.name + " turn");
            }
        }
        {
            ResearchState s = start;
            Research r(s, rules);
            bool error = false;
            for (int p = 0; p < s.num_players; ++p) {
                if (s.players.u8(p, 0x28) != 100) {
                    error = error || !r.ai_select_target(p).has_value();
                }
            }
            CHECK(error == c.ai.error);
            if (!error) {
                expect_stage(start, s, c.ai, c.name + " ai");
            }
        }
        for (const auto& [p, want] : c.human) {
            ResearchState s = start;
            Research r(s, rules);
            const auto v = r.human_choices(p);
            CHECK(!v.has_value() == want.error);
            std::vector<int> flat;
            for (const auto& ch : v.value_or(std::vector<Research::HumanChoice>{})) {
                flat.push_back(ch.column);
                flat.push_back(ch.field);
                flat.push_back(static_cast<int>(ch.apps.size()));
                flat.insert(flat.end(), ch.apps.begin(), ch.apps.end());
            }
            CHECK(flat == want.list);
        }
        ++compared;
    }
    std::cout << "research save parity: " << compared << " saves compared (turn, AI choice, human list)\n";
}
