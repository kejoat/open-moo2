// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test: the C++ economy on the player's real saves against the model original/tools/economy.py
// (which equals the original, docs/re/economy.md). Runs only when OPENMOO2_ECONOMY_CASES names a case file written by
// original/tools/economy_save_cases.py and MOO2_SAVE_DIR the folder with the saves. Neither is in the repository;
// the test runs on the owner's PC only.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "economy_support.hpp"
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

// Result of one stage of the model: generator state, effects and changed bytes.
struct SaveStage {
    bool present = false;
    std::uint32_t rng = 0;
    std::vector<economy_cases::EffectRec> effects;
    std::vector<economy_cases::Diff> diffs;
};
// One save of the case file with the expected result of each stage.
struct SaveCase {
    std::string name;
    SaveStage pass;
    SaveStage turn;
};

// Parses the case file.
std::vector<SaveCase> read_cases(const std::string& path) {
    std::ifstream in(path);
    std::vector<SaveCase> out;
    std::string line;
    SaveStage* stage = nullptr;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "save") {
            out.emplace_back();
            ls >> out.back().name;
        } else if (key == "stage" && !out.empty()) {
            std::string which;
            ls >> which;
            stage = which == "pass" ? &out.back().pass : &out.back().turn;
            stage->present = true;
        } else if (key == "rng" && stage != nullptr) {
            ls >> stage->rng;
        } else if (key == "effect" && stage != nullptr) {
            economy_cases::EffectRec e{};
            int kind = 0;
            ls >> kind >> e.colony >> e.value;
            e.kind = static_cast<std::uint8_t>(kind);
            stage->effects.push_back(e);
        } else if (key == "d" && stage != nullptr) {
            int table = 0;
            int rec = 0;
            int off = 0;
            int value = 0;
            ls >> table >> rec >> off >> value;
            stage->diffs.push_back({static_cast<std::uint8_t>(table), static_cast<std::uint16_t>(rec),
                                    static_cast<std::uint16_t>(off), static_cast<std::uint8_t>(value)});
        }
    }
    return out;
}

}  // namespace

TEST_CASE("economy: the C++ pass and turn reproduce the model on the player's saves", "[economy][data]") {
    const std::string cases_path = env_value("OPENMOO2_ECONOMY_CASES");
    const std::string save_dir = env_value("MOO2_SAVE_DIR");
    if (cases_path.empty() || save_dir.empty()) {
        SKIP("OPENMOO2_ECONOMY_CASES and MOO2_SAVE_DIR are not set");
    }
    const EconomyRules rules = test::classic_economy_rules();
    const auto cases = read_cases(cases_path);
    REQUIRE_FALSE(cases.empty());
    int compared = 0;
    for (const auto& c : cases) {
        const auto saved = save::read_save_file(fs::path(save_dir) / c.name);
        REQUIRE(saved.has_value());
        auto start = save::to_economy_state(*saved, c.name);
        REQUIRE(start.has_value());
        EconomyState s = *start;
        Economy econ(s, rules);
        econ.all_colony_calculations();
        test::expect_tables(*start, s, {c.pass.diffs, 0, {}}, c.name + " pass");
        CHECK(s.faults() == 0);
        s = *start;
        econ.all_colony_calculations();
        econ.apply_all_colony_changes(false);
        econ.all_colony_calculations();
        test::expect_tables(*start, s, {c.turn.diffs, 0, {}}, c.name + " turn");
        CHECK(s.rng.seed() == c.turn.rng);
        REQUIRE(s.effects.size() == c.turn.effects.size());
        for (std::size_t i = 0; i < s.effects.size(); ++i) {
            CHECK(static_cast<int>(s.effects[i].kind) == c.turn.effects[i].kind);
            CHECK(s.effects[i].colony == c.turn.effects[i].colony);
            CHECK(s.effects[i].value == c.turn.effects[i].value);
        }
        // Write the turn back (#118): the file must be one the original loads, and reading it again gives the state.
        save::SaveFile written = *saved;
        REQUIRE_FALSE(save::apply_economy_state(written, s, c.name));
        const auto bytes = save::serialize_original_save(written, c.name);
        REQUIRE(bytes.has_value());
        const auto reread = save::parse_save(*bytes, c.name);
        REQUIRE(reread.has_value());
        const auto again = save::to_economy_state(*reread, c.name);
        REQUIRE(again.has_value());
        CHECK(again->colonies.bytes() == s.colonies.bytes());
        CHECK(again->players.bytes() == s.players.bytes());
        CHECK(again->planets.bytes() == s.planets.bytes());
        CHECK(again->stars.bytes() == s.stars.bytes());
        CHECK(again->ships.bytes() == s.ships.bytes());
        CHECK(again->leaders.bytes() == s.leaders.bytes());
        CHECK(again->events.bytes() == s.events.bytes());
        CHECK(again->rng.seed() == s.rng.seed());
        CHECK(again->num_colonies == s.num_colonies);
        CHECK(again->num_ships == s.num_ships);
        // Optional: keep the written saves for a load check in the original (OPENMOO2_WRITEBACK_DIR, under local/).
        if (const std::string out_dir = env_value("OPENMOO2_WRITEBACK_DIR"); !out_dir.empty()) {
            fs::create_directories(out_dir);
            REQUIRE(save::write_original_save_file(fs::path(out_dir) / c.name, written).has_value());
        }
        ++compared;
    }
    std::cout << "economy save parity: " << compared << " saves compared, colony and player tables byte for byte\n";
}
