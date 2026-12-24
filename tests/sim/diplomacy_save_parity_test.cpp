// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test: the C++ diplomacy and espionage code on the player's real saves against the models
// original/tools/diplomacy*.py and espionage.py. Runs only when OPENMOO2_DIPLOMACY_CASES names a case file written by
// original/tools/diplomacy_save_cases.py and MOO2_SAVE_DIR the folder with the saves. Neither is in the repository; the
// test runs on the owner's PC only.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "diplomacy_support.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/sim/espionage.hpp"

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
    bool present = false;
    bool error = false;
    std::uint32_t rng = 0;
    std::vector<std::vector<std::int64_t>> effects;
    std::vector<std::int64_t> skills;
    std::vector<dip_cases::Diff> diffs;
};
// One save of the case file with the expected result of each stage.
struct SaveCase {
    std::string name;
    Stage dip;
    Stage esp;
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
            stage = which == "dip" ? &out.back().dip : which == "esp" ? &out.back().esp : nullptr;
            if (stage != nullptr) {
                stage->present = true;
            }
        } else if (key == "error" && stage != nullptr) {
            stage->error = true;
        } else if (key == "rng" && stage != nullptr) {
            ls >> stage->rng;
        } else if (key == "effect" && stage != nullptr) {
            std::vector<std::int64_t> row;
            std::int64_t v = 0;
            while (ls >> v) {
                row.push_back(v);
            }
            stage->effects.push_back(row);
        } else if (key == "skills" && stage != nullptr) {
            std::int64_t v = 0;
            while (ls >> v) {
                stage->skills.push_back(v);
            }
        } else if (key == "d" && stage != nullptr) {
            int player = 0;
            int off = 0;
            int value = 0;
            ls >> player >> off >> value;
            stage->diffs.push_back(
                {static_cast<std::uint8_t>(player), static_cast<std::uint16_t>(off), static_cast<std::uint8_t>(value)});
        }
    }
    return out;
}

// Compares the player table with the start table plus the model's changes.
void expect_players(const RecordTable& start, const RecordTable& got, const Stage& want, const std::string& tag) {
    std::vector<std::uint8_t> bytes = start.bytes();
    const auto size = static_cast<std::size_t>(start.record_size());
    for (const auto& d : want.diffs) {
        bytes[static_cast<std::size_t>(d.player) * size + d.off] = d.value;
    }
    CHECK(bytes == got.bytes());
    INFO(tag);
}

}  // namespace

TEST_CASE("diplomacy and espionage: the C++ turn steps reproduce the models on the player's saves",
          "[diplomacy][espionage][data]") {
    const std::string cases_path = env_value("OPENMOO2_DIPLOMACY_CASES");
    const std::string save_dir = env_value("MOO2_SAVE_DIR");
    if (cases_path.empty() || save_dir.empty()) {
        SKIP("OPENMOO2_DIPLOMACY_CASES and MOO2_SAVE_DIR are not set");
    }
    const test::DipRules rules = test::classic_diplomacy_rules();
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto economy = EconomyRules::from_rule_file(*file);
    REQUIRE(economy.has_value());
    const auto esp_rules = EspionageRules::from_rule_file(*file);
    REQUIRE(esp_rules.has_value());
    const auto cases = read_cases(cases_path);
    REQUIRE_FALSE(cases.empty());
    int compared = 0;
    for (const auto& c : cases) {
        auto saved = save::read_save_file(fs::path(save_dir) / c.name);
        REQUIRE(saved.has_value());
        save::apply_load_fixups(*saved);  // the original loaded the file
        auto research = save::to_research_state(*saved, c.name);
        REQUIRE(research.has_value());
        auto eco = save::to_economy_state(*saved, c.name);
        REQUIRE(eco.has_value());
        DiplomacyState start;
        start.core = *research;
        start.galaxy_size = saved->header.raw[0x104];
        if (c.dip.present) {
            DiplomacyState s = start;
            Diplomacy d(s, rules.dip, rules.research);
            d.pending_actions();
            d.turn_begin();
            d.ai_planners();
            d.attitude_drift();
            d.ai_messages();
            d.turn_start();
            CHECK(d.failed() == c.dip.error);
            if (!d.failed()) {
                expect_players(start.core.players, s.core.players, c.dip, c.name + " dip");
                CHECK(s.core.rng.seed() == c.dip.rng);
                std::vector<std::vector<std::int64_t>> effects;
                for (const auto& e : s.effects) {
                    effects.push_back({static_cast<std::int64_t>(e.kind), e.a, e.b});
                }
                CHECK(effects == c.dip.effects);
            }
        }
        if (c.esp.present) {
            EspionageState s;
            s.dip = start;
            s.leaders = eco->leaders;
            s.colonies = eco->colonies;
            s.colony_count = eco->num_colonies;
            s.star_stat.fill(1);
            Espionage e(s, *esp_rules, rules.dip, rules.research, *economy);
            const bool ok = e.turn();
            CHECK(ok);
            CHECK(e.failed() == c.esp.error);
            if (!e.failed() && ok) {
                expect_players(start.core.players, s.dip.core.players, c.esp, c.name + " esp");
                CHECK(s.dip.core.rng.seed() == c.esp.rng);
                std::vector<std::vector<std::int64_t>> effects;
                for (const auto& fx : s.effects) {
                    std::vector<std::int64_t> row{static_cast<std::int64_t>(fx.kind)};
                    row.insert(row.end(), fx.v.begin(), fx.v.end());
                    effects.push_back(row);
                }
                CHECK(effects == c.esp.effects);
                CHECK(std::vector<std::int64_t>(s.skills.begin(), s.skills.begin() + 2 * kLayout8.slots) ==
                      c.esp.skills);
            }
        }
        ++compared;
    }
    std::cout << "diplomacy save parity: " << compared << " saves compared (diplomacy turn, espionage step)\n";
}
