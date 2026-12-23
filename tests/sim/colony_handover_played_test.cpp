// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated test of the council's colony bodies (issue #207): the cases of
// original/tools/oracle/colony_handover_ref.py hold a save, the save after the original's colony hand-over or colony
// destruction (run in the routine oracle with everything it calls) and the draws. The C++ bodies must end with the same
// colony, planet, star and player tables, the same draws and the same random state. Runs only when
// OPENMOO2_HANDOVER_CASES names a folder of cases (the player's data: never in the repository).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn.hpp"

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

// One case folder: which routine, on which colony, and what the original did.
struct HandoverCase {
    std::string op;
    int colony = 0;
    int owner = 0;
    std::uint32_t end = 0;
    std::vector<std::uint32_t> draws;
};

// Parses one case file.
HandoverCase read_case(const fs::path& path) {
    HandoverCase c;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "op") {
            ls >> c.op >> c.colony >> c.owner;
        } else if (key == "end") {
            std::string v;
            ls >> v;
            c.end = static_cast<std::uint32_t>(std::stoul(v, nullptr, 16));
        } else if (key == "draw") {
            std::uint32_t n = 0;
            ls >> n;
            c.draws.push_back(n);
        }
    }
    return c;
}

constexpr int kTables = 5;
const char* const kTableNames[kTables] = {"players", "colonies", "planets", "stars", "ships"};

// The record tables of a state, for comparing them one by one.
std::array<const RecordTable*, kTables> tables_of(const TurnState& t) {
    return {&t.players, &t.colonies, &t.planets, &t.stars, &t.ships};
}

// Reports the tables that differ and returns the number of differing bytes.
std::size_t compare_tables(const std::string& name, const TurnState& ours, const TurnState& orig) {
    std::size_t total = 0;
    const auto a = tables_of(ours);
    const auto b = tables_of(orig);
    for (std::size_t t = 0; t < static_cast<std::size_t>(kTables); ++t) {
        const auto& x = a[t]->bytes();
        const auto& y = b[t]->bytes();
        const auto rec = static_cast<std::size_t>(a[t]->record_size());
        std::size_t shown = 0;
        for (std::size_t i = 0; i < std::min(x.size(), y.size()); ++i) {
            if (x[i] != y[i]) {
                ++total;
                if (shown++ < 8) {
                    std::cout << "  " << name << ": " << kTableNames[t] << " record " << i / rec << " +0x" << std::hex
                              << i % rec << std::dec << ": C++ " << int(x[i]) << " original " << int(y[i]) << "\n";
                }
            }
        }
    }
    return total;
}

}  // namespace

TEST_CASE("council bodies: a colony's hand-over and destruction equal the original's on the oracle cases",
          "[turn][council][data]") {
    const std::string dir = env_value("OPENMOO2_HANDOVER_CASES");
    if (dir.empty()) {
        SKIP("OPENMOO2_HANDOVER_CASES is not set");
    }
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    std::vector<fs::path> cases;
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.path().extension() == ".case") {
            cases.push_back(e.path());
        }
    }
    std::sort(cases.begin(), cases.end());
    REQUIRE_FALSE(cases.empty());
    int equal = 0;
    for (const auto& path : cases) {
        const std::string name = path.stem().string();
        const HandoverCase hc = read_case(path);
        const auto before = save::read_save_file(fs::path(dir) / (name + ".GAM"));
        const auto after = save::read_save_file(fs::path(dir) / (name + ".after.GAM"));
        REQUIRE(before.has_value());
        REQUIRE(after.has_value());
        auto loaded = save::to_turn_state(*before, name);
        auto wanted = save::to_turn_state(*after, name + ".after");
        REQUIRE(loaded.has_value());
        REQUIRE(wanted.has_value());
        TurnState ts = std::move(*loaded);
        const TurnState orig = std::move(*wanted);
        if (hc.op == "transfer") {
            apply_colony_hand_over(ts, *rules, hc.colony, hc.owner);
        } else {
            apply_colony_destruction(ts, *rules, hc.colony);
        }
        std::vector<std::uint32_t> got;
        for (const Draw& d : ts.draws) {
            got.push_back(d.n);
        }
        const std::size_t diff = compare_tables(name, ts, orig);
        const bool same = got == hc.draws && ts.rng.seed() == hc.end && diff == 0;
        std::cout << "handover case " << name << " (" << hc.op << "): " << (same ? "EQUAL" : "differs") << ", draws "
                  << got.size() << "/" << hc.draws.size() << ", table bytes " << diff << "\n";
        equal += same ? 1 : 0;
        CHECK(same);
    }
    std::cout << "handover cases equal: " << equal << " of " << cases.size() << "\n";
}
